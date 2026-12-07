import json
from dataclasses import dataclass
from typing import Any


class InvalidMessage(ValueError):
    """Raised when an incoming websocket message doesn't match the contract."""


@dataclass(frozen=True)
class Message:
    """Wire format: {"key": "<str>", "params": {<json object>}}

    "request_id" is present when the server expects an ack and a result.
    """

    key: str
    params: dict[str, Any]
    request_id: str | None = None

    @classmethod
    def parse(cls, raw: str | bytes) -> "Message":
        try:
            data = json.loads(raw)
        except json.JSONDecodeError as e:
            raise InvalidMessage(f"not valid JSON: {e}") from e

        if not isinstance(data, dict):
            raise InvalidMessage("message must be a JSON object")

        key = data.get("key")
        if not isinstance(key, str) or not key:
            raise InvalidMessage("'key' must be a non-empty string")

        params = data.get("params")
        if not isinstance(params, dict):
            raise InvalidMessage("'params' must be a JSON object")

        request_id = data.get("request_id")
        if request_id is not None and not isinstance(request_id, str):
            raise InvalidMessage("'request_id' must be a string")

        return cls(key=key, params=params, request_id=request_id)
