import asyncio
import json
import socket
import sys
from concurrent.futures import ThreadPoolExecutor

import websockets

from dispatcher import Dispatcher
from message import InvalidMessage, Message
from method_trigger import Media
from Methods.print_message import PrintMessage
from Methods.slow_report import SlowReport
from Methods.test_async_method import TestAsyncMethod
from result_channel import Result, ResultChannel

DEFAULT_URL = "ws://127.0.0.1:8000/ws"
DEVICE_NAME = socket.gethostname()
DEVICE_DESCRIPTION = "Python client"
MAX_WORKERS = 4


def execute(dispatcher: Dispatcher, message: Message) -> Result:
    """Runs on a worker thread. Never raises."""
    try:
        value = dispatcher.dispatch(message)
        result = Result(message.request_id, "done", data=value)
        if isinstance(value, Media):
            result.data = value.data
            result.content = value.content
            result.content_type = value.content_type
        json.dumps(result.data)  # fail here rather than while sending
        return result
    except Exception as e:
        print(f"Trigger {message.key!r} failed: {e!r}", flush=True)
        return Result(message.request_id, "failed", error=repr(e))


class Client:
    def __init__(self, url: str, dispatcher: Dispatcher) -> None:
        self._url = url
        self._dispatcher = dispatcher
        self._results = ResultChannel(url.rstrip("/") + "/results")
        self._pool = ThreadPoolExecutor(max_workers=MAX_WORKERS)
        self._identity: dict = {}  # device_id and token, reused on reconnect
        self._running: set[asyncio.Task] = set()

    async def run(self) -> None:
        sender = asyncio.create_task(self._results.run())
        try:
            # iterating over connect() reconnects with backoff
            async for ws in websockets.connect(self._url):
                try:
                    await self._session(ws)
                except websockets.ConnectionClosed:
                    pass
                print("Connection lost, reconnecting", flush=True)
                await asyncio.sleep(1)
        finally:
            sender.cancel()
            self._pool.shutdown(wait=False, cancel_futures=True)

    async def _session(self, ws) -> None:
        params = {"name": DEVICE_NAME, "description": DEVICE_DESCRIPTION}
        params.update(self._identity)
        await ws.send(json.dumps({"key": "register", "params": params}))

        reply = json.loads(await ws.recv())
        self._identity = {"device_id": reply["device_id"], "token": reply["token"]}
        self._results.set_credentials(**self._identity)
        print(f"Connected as device {reply['device_id']}", flush=True)

        async for raw in ws:
            try:
                message = Message.parse(raw)
            except InvalidMessage as e:
                print(f"Ignoring invalid message ({e}): {raw!r}", flush=True)
                continue
            await self._handle(ws, message)

    async def _handle(self, ws, message: Message) -> None:
        known = self._dispatcher.has(message.key)
        if not known:
            print(f"No trigger registered for key {message.key!r}", flush=True)
        if message.request_id:
            ack = {"type": "ack", "request_id": message.request_id, "status": "ok"}
            if not known:
                ack.update(status="rejected", error=f"unknown key {message.key!r}")
            await ws.send(json.dumps(ack))  # ack first, then start the work
        if known:
            task = asyncio.create_task(self._work(message))
            self._running.add(task)
            task.add_done_callback(self._running.discard)

    async def _work(self, message: Message) -> None:
        result = await asyncio.get_running_loop().run_in_executor(
            self._pool, execute, self._dispatcher, message
        )
        if message.request_id:  # broadcasts are fire-and-forget
            self._results.put(result)


def main() -> None:
    url = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_URL

    # Register the methods this client supports here.
    dispatcher = Dispatcher(
        PrintMessage(),
        SlowReport(),
        TestAsyncMethod(),
    )
    print(f"Registered triggers: {dispatcher.keys}", flush=True)

    try:
        asyncio.run(Client(url, dispatcher).run())
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
