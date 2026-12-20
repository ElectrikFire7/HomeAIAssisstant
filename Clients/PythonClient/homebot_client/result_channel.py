import asyncio
import json
import logging
from dataclasses import dataclass
from typing import Any

import websockets

CHUNK_BYTES = 64 * 1024
RETRY_SECONDS = 2

logger = logging.getLogger(__name__)


@dataclass
class Result:
    request_id: str
    status: str  # done | failed
    data: Any = None
    error: str | None = None
    content: bytes = b""
    content_type: str | None = None


class ResultChannel:
    """Sends queued results one at a time over the second websocket.

    A result stays queued until the server confirms it, surviving reconnects
    (not client restarts).
    """

    def __init__(self, url: str) -> None:
        self._url = url
        self._queue: asyncio.Queue[Result] = asyncio.Queue()
        self._credentials: dict | None = None
        self._ready = asyncio.Event()

    def set_credentials(self, device_id: str, token: str) -> None:
        self._credentials = {"device_id": device_id, "token": token}
        self._ready.set()

    def put(self, result: Result) -> None:
        self._queue.put_nowait(result)

    async def run(self) -> None:
        pending: Result | None = None
        while True:
            if pending is None:
                pending = await self._queue.get()
            await self._ready.wait()
            try:
                logger.info("Opening result channel %s", self._url)
                async with websockets.connect(self._url) as ws:
                    await ws.send(json.dumps(self._credentials))
                    await ws.recv()  # ready
                    logger.info("Result channel ready")
                    while True:
                        await self._send(ws, pending)
                        pending = None
                        pending = await self._queue.get()
            except (OSError, websockets.WebSocketException) as e:
                if pending:
                    logger.warning("Result channel error, will retry: %s", e)
                    await asyncio.sleep(RETRY_SECONDS)

    async def _send(self, ws, result: Result) -> None:
        header = {
            "type": "result",
            "request_id": result.request_id,
            "status": result.status,
            "data": result.data,
            "error": result.error,
            "content_type": result.content_type,
            "size": len(result.content),
        }
        logger.info(
            "Uploading result %s: %s, %d file bytes",
            result.request_id, result.status, len(result.content),
        )
        await ws.send(json.dumps(header))
        for start in range(0, len(result.content), CHUNK_BYTES):
            await ws.send(result.content[start : start + CHUNK_BYTES])
        await ws.send(json.dumps({"type": "end", "request_id": result.request_id}))

        reply = json.loads(await ws.recv())
        # "rejected" is final: resending the same result would fail again
        logger.info("Result %s: %s", result.request_id, reply["type"])
