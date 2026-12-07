from abc import ABC, abstractmethod
from dataclasses import dataclass
from typing import Any


@dataclass
class Media:
    """Return this from methodCall to send a file back, with optional JSON data."""

    content: bytes
    content_type: str = "application/octet-stream"
    data: Any = None


class MethodTrigger(ABC):
    """Interface for anything that can be triggered by key.

    Every implementation must provide a string `key` (as a class attribute or
    a property) and implement `methodCall`.
    """

    @property
    @abstractmethod
    def key(self) -> str:
        """Unique string key identifying this trigger."""

    @abstractmethod
    def methodCall(self, params: Any) -> Any:
        """Runs on a worker thread, so it may block, and must be thread-safe.

        Return None, any JSON-serialisable value, or Media.
        """

    def __init__(self) -> None:
        if not isinstance(self.key, str) or not self.key:
            raise TypeError(
                f"{type(self).__name__}.key must be a non-empty str, got {self.key!r}"
            )
