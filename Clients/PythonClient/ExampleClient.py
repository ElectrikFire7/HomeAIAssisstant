"""Example client: python ExampleClient.py [url]"""

import logging
import sys

from homebot_client import HomeBotClient

from examples.print_message import PrintMessage
from examples.slow_report import SlowReport
from examples.test_async_method import TestAsyncMethod

DEFAULT_URL = "ws://127.0.0.1:8000/ws"


def main() -> None:
    logging.basicConfig(level=logging.INFO, format="%(message)s")
    url = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_URL
    HomeBotClient(
        url,
        [PrintMessage(), SlowReport(), TestAsyncMethod()],
        description="Example client",
    ).run()


if __name__ == "__main__":
    main()
