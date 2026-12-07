import time
from typing import Any

from method_trigger import Media, MethodTrigger


class SlowReport(MethodTrigger):
    """Demo of background work: waits, then returns a file and some data."""

    key = "slow_report"

    def methodCall(self, params: Any) -> Media:
        seconds = float(params.get("seconds", 3))
        size_kb = int(params.get("size_kb", 200))
        time.sleep(seconds)
        return Media(
            content=b"x" * (size_kb * 1024),
            content_type="text/plain",
            data={"waited_seconds": seconds},
        )
