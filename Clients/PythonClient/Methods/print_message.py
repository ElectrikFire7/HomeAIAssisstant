from typing import Any

from method_trigger import MethodTrigger


class PrintMessage(MethodTrigger):
    key = "print_message"

    def methodCall(self, params: Any) -> None:
        message = params.get("message") if isinstance(params, dict) else None
        print(f"Message: {message}", flush=True)
