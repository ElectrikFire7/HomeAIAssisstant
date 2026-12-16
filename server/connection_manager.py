import asyncio
import secrets
from uuid import uuid4

from fastapi import WebSocket

from device import Device


class ConnectionManager:
    def __init__(self) -> None:
        self._connections: dict[str, tuple[Device, WebSocket]] = {}
        self._tokens: dict[str, str] = {}  # device_id -> secret
        self._acks: dict[str, tuple[str, asyncio.Future]] = {}  # by request_id

    def register(
        self,
        websocket: WebSocket,
        name: str,
        description: str,
        device_id: str | None = None,
        token: str | None = None,
    ) -> tuple[Device, str]:
        """A reconnecting device that presents its token keeps its device_id."""
        if not (device_id and token and self.authenticate(device_id, token)):
            device_id, token = str(uuid4()), secrets.token_urlsafe(32)
            self._tokens[device_id] = token
        device = Device(device_id, name, description)
        self._connections[device_id] = (device, websocket)
        return device, token

    def authenticate(self, device_id: str, token: str) -> bool:
        expected = self._tokens.get(device_id)
        return expected is not None and secrets.compare_digest(
            expected.encode(), token.encode()
        )

    def remove(self, websocket: WebSocket) -> None:
        for device_id, (_, current) in list(self._connections.items()):
            if current is websocket:
                del self._connections[device_id]
                for owner, future in self._acks.values():
                    if owner == device_id and not future.done():
                        future.set_exception(ConnectionError("device disconnected"))

    def is_connected(self, device_id: str) -> bool:
        return device_id in self._connections

    @property
    def count(self) -> int:
        return len(self._connections)

    @property
    def devices(self) -> list[Device]:
        return [device for device, _ in self._connections.values()]

    async def broadcast(self, data: dict) -> int:
        """Send a JSON message to every connected client. Returns delivery count."""
        sent = 0
        for _, websocket in list(self._connections.values()):
            try:
                await websocket.send_json(data)
                sent += 1
            except Exception:
                self.remove(websocket)
        return sent

    async def send(self, device_id: str, data: dict) -> bool:
        """Fire and forget: send a JSON message to one device, no ack awaited."""
        entry = self._connections.get(device_id)
        if entry is None:
            return False
        _, websocket = entry
        try:
            await websocket.send_json(data)
        except Exception:
            self.remove(websocket)
            return False
        return True

    async def send_command(self, device_id: str, command: dict, timeout: float) -> dict:
        """Send a command to one device and wait for its ack.

        Raises TimeoutError or ConnectionError.
        """
        _, websocket = self._connections[device_id]
        request_id = command["request_id"]
        future = asyncio.get_running_loop().create_future()
        self._acks[request_id] = (device_id, future)
        try:
            try:
                await websocket.send_json(command)
            except Exception as e:
                raise ConnectionError("could not send to device") from e
            return await asyncio.wait_for(future, timeout)
        finally:
            self._acks.pop(request_id, None)

    def resolve_ack(self, device_id: str, ack: dict) -> None:
        owner, future = self._acks.get(str(ack.get("request_id")), (None, None))
        if future and owner == device_id and not future.done():
            future.set_result(ack)


manager = ConnectionManager()
