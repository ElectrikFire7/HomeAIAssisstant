from dataclasses import asdict
from typing import Any

from fastapi import APIRouter
from pydantic import BaseModel, Field

from connection_manager import manager

send_router = APIRouter(tags=["send"])


class SendRequest(BaseModel):
    key: str = Field(min_length=1)
    params: dict[str, Any] = Field(default_factory=dict)


@send_router.post("/send")
async def send(request: SendRequest) -> dict:
    """Broadcast {"key", "params"} to every connected websocket client."""
    delivered = await manager.broadcast(request.model_dump())
    return {"delivered": delivered}


@send_router.get("/devices")
async def devices() -> list[dict]:
    """List the devices currently connected."""
    return [asdict(device) for device in manager.devices]


@send_router.get("/test")
async def test(message: str = "hello from browser") -> dict:
    """Browser-friendly: GET /test?message=hi broadcasts a print_message."""
    data = {"key": "print_message", "params": {"message": message}}
    delivered = await manager.broadcast(data)
    return {"delivered": delivered, "sent": data}
