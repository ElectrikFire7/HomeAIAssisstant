# homebot-client

Install from this folder:

    pip install .

Use:

```python
from homebot_client import HomeBotClient, MethodTrigger


class PrintMessage(MethodTrigger):
    key = "print_message"

    def methodCall(self, params):
        print(params.get("message"))


HomeBotClient("ws://127.0.0.1:8000/ws", [PrintMessage()]).run()
```

`run()` blocks until Ctrl+C and reconnects if the connection drops.

`methodCall` runs on a worker thread, so it may block and must be thread-safe.
Return `None`, a JSON-serialisable value, or `Media` to send a file back.

Optional arguments: `name` (default: hostname), `description`, `max_workers`.

The client logs to the `homebot_client` logger; call
`logging.basicConfig(level=logging.INFO)` to see its messages.

## Class diagram

You only use `HomeBotClient`, `MethodTrigger` and `Media`; the rest is internal.

```mermaid
classDiagram
    direction TB

    class HomeBotClient {
        +run() None
    }
    class MethodTrigger {
        <<abstract>>
        +key str
        +methodCall(params) Any
    }
    class Media {
        <<dataclass>>
        +content bytes
        +content_type str
        +data Any
    }
    class YourTrigger {
        +key str
        +methodCall(params) Any
    }
    class Dispatcher {
        <<internal>>
        +keys list~str~
        +register(trigger) None
        +has(key) bool
        +dispatch(message) Any
    }
    class Message {
        <<internal>>
        +key str
        +params dict
        +request_id str
        +parse(raw)$ Message
    }
    class ResultChannel {
        <<internal>>
        +set_credentials(device_id, token) None
        +put(result) None
        +run() None
    }
    class Result {
        <<internal>>
        +request_id str
        +status str
        +data Any
        +error str
        +content bytes
        +content_type str
    }

    MethodTrigger <|-- YourTrigger : implements
    HomeBotClient *-- Dispatcher
    HomeBotClient *-- ResultChannel
    Dispatcher o-- "*" MethodTrigger : routes by key
    HomeBotClient ..> Message : parses
    Dispatcher ..> Message : reads
    MethodTrigger ..> Media : may return
    HomeBotClient ..> Result : creates
    ResultChannel o-- "*" Result : queues and sends
```
