import time
from datetime import datetime
from typing import Any

from method_trigger import Media, MethodTrigger


class TestAsyncMethod(MethodTrigger):
    """Tests the results channel: simulates slow work, then sends back a file.

    params (all optional):
        seconds: how long to "work" (default 5)
        message: text echoed back in the data and the file
        fail:    true to test the failure path
    """

    key = "test_async"

    def methodCall(self, params: Any) -> Media:
        seconds = float(params.get("seconds", 5))
        message = str(params.get("message", "hello"))

        print(f"test_async: working for {seconds}s", flush=True)
        time.sleep(seconds)  # blocking is fine: this runs on a worker thread

        if params.get("fail"):
            raise RuntimeError("test_async was asked to fail")

        finished_at = datetime.now().isoformat(timespec="seconds")
        print("test_async: done", flush=True)
        return Media(
            content=f"{message}\nfinished at {finished_at}\n".encode(),
            content_type="text/plain",
            data={"message": message, "finished_at": finished_at},
        )
