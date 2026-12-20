import asyncio
import json
import logging
import socket
import time
from collections.abc import Iterable
from concurrent.futures import ThreadPoolExecutor

import websockets

from .dispatcher import Dispatcher
from .message import InvalidMessage, Message
from .method_trigger import Media, MethodTrigger
from .result_channel import Result, ResultChannel

logger = logging.getLogger(__name__)


def execute(dispatcher: Dispatcher, message: Message) -> Result:
    """Runs on a worker thread. Never raises."""
    started = time.monotonic()
    logger.info("Running %r", message.key)
    try:
        value = dispatcher.dispatch(message)
        result = Result(message.request_id, "done", data=value)
        if isinstance(value, Media):
            result.data = value.data
            result.content = value.content
            result.content_type = value.content_type
        json.dumps(result.data)  # fail here rather than while sending
        logger.info(
            "Trigger %r finished in %.1fs (%d file bytes)",
            message.key, time.monotonic() - started, len(result.content),
        )
        return result
    except Exception as e:
        logger.exception("Trigger %r failed", message.key)
        return Result(message.request_id, "failed", error=repr(e))


class HomeBotClient:
    """Connects to a HomeBot server and runs triggers when it asks.

        HomeBotClient("ws://127.0.0.1:8000/ws", [MyTrigger()]).run()
    """

    def __init__(
        self,
        url: str,
        triggers: Iterable[MethodTrigger],
        *,
        name: str | None = None,
        description: str = "Python client",
        max_workers: int = 4,
    ) -> None:
        self._url = url
        self._dispatcher = Dispatcher(*triggers)
        self._name = name or socket.gethostname()
        self._description = description
        self._max_workers = max_workers
        self._identity: dict = {}  # device_id and token, reused on reconnect
        self._running: set[asyncio.Task] = set()

    def run(self) -> None:
        """Run the client. Blocks until Ctrl+C."""
        try:
            asyncio.run(self._serve())
        except KeyboardInterrupt:
            pass

    async def _serve(self) -> None:
        # created here so that they belong to this run's event loop
        self._results = ResultChannel(self._url.rstrip("/") + "/results")
        self._pool = ThreadPoolExecutor(max_workers=self._max_workers)
        logger.info("Registered triggers: %s", self._dispatcher.keys)
        logger.info("Connecting to %s as %r", self._url, self._name)
        sender = asyncio.create_task(self._results.run())
        try:
            # iterating over connect() reconnects with backoff
            async for ws in websockets.connect(self._url):
                try:
                    await self._session(ws)
                except websockets.ConnectionClosed as e:
                    logger.warning("Server closed the connection: %s", e)
                logger.warning("Connection lost, reconnecting")
                await asyncio.sleep(1)
        finally:
            sender.cancel()
            self._pool.shutdown(wait=False, cancel_futures=True)

    async def _session(self, ws) -> None:
        params = {"name": self._name, "description": self._description}
        params.update(self._identity)
        logger.info("Connected, registering")
        await ws.send(json.dumps({"key": "register", "params": params}))

        reply = json.loads(await ws.recv())
        self._identity = {"device_id": reply["device_id"], "token": reply["token"]}
        self._results.set_credentials(**self._identity)
        logger.info("Connected as device %s", reply["device_id"])

        async for raw in ws:
            try:
                message = Message.parse(raw)
            except InvalidMessage as e:
                logger.warning("Ignoring invalid message (%s): %r", e, raw)
                continue
            await self._handle(ws, message)

    async def _handle(self, ws, message: Message) -> None:
        logger.info(
            "Received %r with params %s (%s)",
            message.key,
            message.params,
            f"request {message.request_id}"
            if message.request_id
            else "no request_id, so no result will be sent back",
        )
        known = self._dispatcher.has(message.key)
        if not known:
            logger.warning("No trigger registered for key %r", message.key)
        if message.request_id:
            ack = {"type": "ack", "request_id": message.request_id, "status": "ok"}
            if not known:
                ack.update(status="rejected", error=f"unknown key {message.key!r}")
            await ws.send(json.dumps(ack))  # ack first, then start the work
            logger.info("Acked request %s: %s", message.request_id, ack["status"])
        if known:
            task = asyncio.create_task(self._work(message))
            self._running.add(task)
            task.add_done_callback(self._running.discard)

    async def _work(self, message: Message) -> None:
        result = await asyncio.get_running_loop().run_in_executor(
            self._pool, execute, self._dispatcher, message
        )
        if message.request_id:  # broadcasts are fire-and-forget
            logger.info("Queued result %s (%s)", result.request_id, result.status)
            self._results.put(result)

