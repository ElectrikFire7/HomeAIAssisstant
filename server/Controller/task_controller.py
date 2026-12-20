from uuid import uuid4

from fastapi import APIRouter, HTTPException
from fastapi.responses import FileResponse

from connection_manager import manager
from Controller.send_controller import SendRequest
from task_store import Task, tasks

task_router = APIRouter(tags=["tasks"])

ACK_TIMEOUT_SECONDS = 5


@task_router.post("/devices/{device_id}/call")
async def call_device(device_id: str, request: SendRequest) -> dict:
    """Call a method on one device. Returns as soon as the device acks."""
    if not manager.is_connected(device_id):
        raise HTTPException(404, "device not connected")

    task = Task(request_id=str(uuid4()), device_id=device_id, key=request.key)
    tasks.add(task)  # before sending, so a fast result always finds it
    command = {"request_id": task.request_id, **request.model_dump()}
    try:
        ack = await manager.send_command(device_id, command, ACK_TIMEOUT_SECONDS)
    except TimeoutError:
        # the device may still be working, so the task stays pending
        raise HTTPException(
            504, {"error": "no ack from device", "request_id": task.request_id}
        )
    except ConnectionError as e:
        task.status, task.error = "failed", str(e)
        raise HTTPException(502, {"error": str(e), "request_id": task.request_id})

    if ack.get("status") != "ok":
        task.status, task.error = "failed", str(ack.get("error"))
        raise HTTPException(422, {"error": task.error, "request_id": task.request_id})
    return {"request_id": task.request_id, "status": "accepted"}


def find_task(request_id: str) -> Task:
    task = tasks.get(request_id)
    if task is None:
        raise HTTPException(404, "unknown request_id")
    return task


@task_router.get("/tasks/{request_id}")
async def get_task(request_id: str) -> dict:
    task = find_task(request_id)
    return {
        "request_id": task.request_id,
        "device_id": task.device_id,
        "key": task.key,
        "status": task.status,
        "data": task.data,
        "error": task.error,
        "content_type": task.content_type,
        "has_file": task.file_path is not None,
    }


@task_router.get("/tasks/{request_id}/file")
async def get_task_file(request_id: str) -> FileResponse:
    task = find_task(request_id)
    if task.file_path is None or not task.file_path.is_file():
        raise HTTPException(404, "no file for this task")
    # always a download: the content type comes from the device and isn't trusted
    return FileResponse(
        task.file_path,
        filename=task.file_path.name,
        headers={"X-Content-Type-Options": "nosniff"},
    )
