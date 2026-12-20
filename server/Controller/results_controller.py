import json
from pathlib import Path
from typing import Any, Literal
from uuid import uuid4

from fastapi import APIRouter, WebSocket, WebSocketDisconnect, status
from pydantic import BaseModel, Field, ValidationError

from agent import agent
from connection_manager import manager
from task_store import Task, tasks

results_router = APIRouter(tags=["results"])

RESULTS_DIR = Path(__file__).resolve().parent.parent / "results"
MAX_FILE_BYTES = 100 * 1024 * 1024


class Credentials(BaseModel):
    device_id: str
    token: str


class ResultHeader(BaseModel):
    type: Literal["result"]
    request_id: str
    status: Literal["done", "failed"]
    data: Any = None
    error: str | None = None
    content_type: str | None = None
    size: int = Field(default=0, ge=0, le=MAX_FILE_BYTES)


class Rejected(Exception):
    pass


def suffix_for(path: Path, content_type: str | None) -> str:
    """File extension, going by the content; the device's type isn't trusted."""
    with path.open("rb") as file:
        start = file.read(8)
    if start.startswith(b"\xff\xd8\xff"):
        return ".jpg"
    if start == b"\x89PNG\r\n\x1a\n":
        return ".png"
    return ".txt" if (content_type or "").startswith("text/") else ".bin"


async def receive_file(
    websocket: WebSocket, header: ResultHeader, device_id: str
) -> Path | None:
    """Read binary chunks until the end frame. Returns the saved file, if any."""
    RESULTS_DIR.mkdir(exist_ok=True)
    part = RESULTS_DIR / f"{uuid4()}.part"
    received = 0
    try:
        with part.open("wb") as file:
            while True:
                frame = await websocket.receive()
                if frame["type"] == "websocket.disconnect":
                    raise WebSocketDisconnect(frame.get("code", 1000))
                chunk = frame.get("bytes")
                if chunk is None:
                    break
                received += len(chunk)
                if received > header.size:
                    raise Rejected("more data than announced")
                file.write(chunk)

        try:
            end = json.loads(frame["text"])
        except json.JSONDecodeError:
            raise Rejected("bad end frame")
        if end != {"type": "end", "request_id": header.request_id}:
            raise Rejected("bad end frame")
        if received != header.size:
            raise Rejected("size mismatch")
        if not received:
            return None
        # both ids are server-generated: the device was authenticated and the
        # request_id was checked against the task store
        folder = RESULTS_DIR / device_id
        folder.mkdir(exist_ok=True)
        suffix = suffix_for(part, header.content_type)
        return part.replace(folder / f"{header.request_id}{suffix}")
    finally:
        part.unlink(missing_ok=True)


def owned_task(header: ResultHeader, device_id: str) -> Task:
    task = tasks.get(header.request_id)
    if task is None or task.device_id != device_id:
        raise Rejected("unknown request_id")
    return task


@results_router.websocket("/ws/results")
async def results_endpoint(websocket: WebSocket) -> None:
    """Results channel. Per result: header (text), chunks (binary), end (text)."""
    await websocket.accept()
    request_id = None
    try:
        try:
            credentials = Credentials.model_validate_json(await websocket.receive_text())
        except ValidationError:
            credentials = None
        if not credentials or not manager.authenticate(
            credentials.device_id, credentials.token
        ):
            await websocket.close(
                code=status.WS_1008_POLICY_VIOLATION, reason="not authorised"
            )
            return
        await websocket.send_json({"type": "ready"})

        while True:
            request_id = None
            try:
                header = ResultHeader.model_validate_json(await websocket.receive_text())
            except ValidationError:
                raise Rejected("invalid result header")
            request_id = header.request_id
            task = owned_task(header, credentials.device_id)
            path = await receive_file(websocket, header, credentials.device_id)

            task.status, task.data, task.error = header.status, header.data, header.error
            task.content_type, task.file_path = header.content_type, path
            if task.session_id and not task.queued:  # a retry mustn't repeat it
                task.queued = True
                agent.ingest(task)
            await websocket.send_json({"type": "stored", "request_id": request_id})
    except Rejected as e:
        await websocket.send_json(
            {"type": "rejected", "request_id": request_id, "reason": str(e)}
        )
        await websocket.close(code=status.WS_1008_POLICY_VIOLATION)
    except WebSocketDisconnect:
        pass
