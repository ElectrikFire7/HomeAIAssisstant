import json
from typing import Literal

from fastapi import APIRouter, WebSocket, WebSocketDisconnect, status
from pydantic import BaseModel, Field, ValidationError

from connection_manager import manager

ws_router = APIRouter(tags=["ws"])


class RegisterParams(BaseModel):
    name: str = Field(min_length=1)
    description: str
    # sent on reconnect to keep the same identity
    device_id: str | None = None
    token: str | None = None


class RegisterMessage(BaseModel):
    """First message a client must send:
    {"key": "register", "params": {"name": "...", "description": "..."}}
    """

    key: Literal["register"]
    params: RegisterParams


@ws_router.websocket("/ws")
async def websocket_endpoint(websocket: WebSocket) -> None:
    """Command channel: commands go out, acks come back."""
    await websocket.accept()
    try:
        try:
            registration = RegisterMessage.model_validate_json(
                await websocket.receive_text()
            )
        except ValidationError:
            await websocket.close(
                code=status.WS_1008_POLICY_VIOLATION, reason="invalid registration"
            )
            return

        device, token = manager.register(websocket, **registration.params.model_dump())
        await websocket.send_json(
            {"type": "registered", "device_id": device.device_id, "token": token}
        )

        while True:
            try:
                message = json.loads(await websocket.receive_text())
            except json.JSONDecodeError:
                continue
            if isinstance(message, dict) and message.get("type") == "ack":
                manager.resolve_ack(device.device_id, message)
    except WebSocketDisconnect:
        pass
    finally:
        manager.remove(websocket)
