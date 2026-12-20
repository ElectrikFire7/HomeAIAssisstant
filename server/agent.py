"""Single-agent Ollama pipeline that can publish method calls to devices."""

import json
import os
from typing import Any

from ollama import AsyncClient

from connection_manager import manager

OLLAMA_HOST = os.getenv("OLLAMA_HOST", "http://127.0.0.1:5009")
OLLAMA_MODEL = os.getenv("OLLAMA_MODEL", "qwen3.5:9b")
OLLAMA_THINK = os.getenv("OLLAMA_THINK", "0") == "1"
MAX_STEPS = 5

SYSTEM_PROMPT = (
    "You control smart-home devices connected to a server. "
    "Call list_devices first to find the right device_id, then call "
    "publish_to_device with the method name and its params. "
    "Messages are fire-and-forget: 'sent' only means the message was "
    "delivered to the device, not that the method succeeded. "
    "Each device's description lists the methods it supports. "
    "If it lists none, assume only print_message(message: str). "
    "Never invent device ids or method names."
)


async def list_devices() -> list[dict]:
    """List the devices currently connected, with their device_id, name and description."""
    return [
        {"device_id": d.device_id, "name": d.name, "description": d.description}
        for d in manager.devices
    ]


async def publish_to_device(
    device_id: str, method: str, params: dict[str, Any] | None = None
) -> dict:
    """Publish a method call to one device (fire and forget, no result is returned).

    Args:
        device_id: The device_id from list_devices.
        method: The key of the method to call on the device, e.g. "print_message".
        params: The method's parameters as a JSON object, e.g. {"message": "hi"}.
    """
    if not isinstance(device_id, str) or not device_id:
        return {"sent": False, "error": "device_id must be a non-empty string"}
    if not isinstance(method, str) or not method:
        return {"sent": False, "error": "method must be a non-empty string"}
    if params is None:
        params = {}
    if not isinstance(params, dict):
        return {"sent": False, "error": "params must be a JSON object"}

    sent = await manager.send(device_id, {"key": method, "params": params})
    if not sent:
        return {"sent": False, "error": "device not connected"}
    return {"sent": True, "note": "delivered; execution result is unknown"}


TOOLS = {fn.__name__: fn for fn in (list_devices, publish_to_device)}


class Agent:
    def __init__(self) -> None:
        self._client = AsyncClient(host=OLLAMA_HOST)
        self._histories: dict[str, list[Any]] = {}

    async def chat(self, session_id: str, prompt: str) -> dict:
        """Run the tool loop. Returns {"reply": str, "tool_calls": [...]}."""
        messages = self._histories.setdefault(
            session_id, [{"role": "system", "content": SYSTEM_PROMPT}]
        )
        messages.append({"role": "user", "content": prompt})
        trace: list[dict] = []

        for _ in range(MAX_STEPS):
            response = await self._client.chat(
                model=OLLAMA_MODEL,
                messages=messages,
                tools=list(TOOLS.values()),
                think=OLLAMA_THINK,
            )
            message = response.message
            # keep history free of the model's reasoning
            messages.append(
                {
                    "role": "assistant",
                    "content": message.content or "",
                    **(
                        {"tool_calls": message.tool_calls}
                        if message.tool_calls
                        else {}
                    ),
                }
            )
            if not message.tool_calls:
                return {"reply": message.content or "", "tool_calls": trace}

            for call in message.tool_calls:
                name, args = call.function.name, dict(call.function.arguments)
                tool = TOOLS.get(name)
                try:
                    result = (
                        await tool(**args)
                        if tool
                        else {"error": f"unknown tool {name}"}
                    )
                except TypeError as e:  # bad arguments from the model
                    result = {"error": str(e)}
                trace.append({"tool": name, "arguments": args, "result": result})
                messages.append(
                    {
                        "role": "tool",
                        "tool_name": name,
                        "content": json.dumps(result),
                    }
                )

        return {"reply": "Stopped: too many tool steps.", "tool_calls": trace}


agent = Agent()
