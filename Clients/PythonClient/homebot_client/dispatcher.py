from typing import Any

from .message import Message
from .method_trigger import MethodTrigger


class Dispatcher:
    """Routes a Message to the registered MethodTrigger with the same key."""

    def __init__(self, *triggers: MethodTrigger) -> None:
        self._triggers: dict[str, MethodTrigger] = {}
        for trigger in triggers:
            self.register(trigger)

    def register(self, trigger: MethodTrigger) -> None:
        if trigger.key in self._triggers:
            raise ValueError(f"duplicate trigger key {trigger.key!r}")
        self._triggers[trigger.key] = trigger

    @property
    def keys(self) -> list[str]:
        return sorted(self._triggers)

    def has(self, key: str) -> bool:
        return key in self._triggers

    def dispatch(self, message: Message) -> Any:
        """Call the trigger and return its result. Exceptions propagate."""
        return self._triggers[message.key].methodCall(message.params)
