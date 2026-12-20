import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

TASK_TIMEOUT_SECONDS = 600


@dataclass
class Task:
    """One command sent to one device, and whatever came back."""

    request_id: str
    device_id: str
    key: str
    status: str = "pending"  # pending | done | failed
    data: Any = None
    error: str | None = None
    content_type: str | None = None
    file_path: Path | None = None
    session_id: str | None = None  # set when the agent made the call
    queued: bool = False  # already handed to the agent
    created_at: float = field(default_factory=time.monotonic)


class TaskStore:
    """In memory: tasks are lost when the server restarts."""

    def __init__(self) -> None:
        self._tasks: dict[str, Task] = {}

    def add(self, task: Task) -> None:
        self._tasks[task.request_id] = task

    def get(self, request_id: str) -> Task | None:
        task = self._tasks.get(request_id)
        if (
            task
            and task.status == "pending"
            and time.monotonic() - task.created_at > TASK_TIMEOUT_SECONDS
        ):
            task.status, task.error = "failed", "timed out waiting for a result"
        return task


tasks = TaskStore()
