# HomeBot server

FastAPI server that keeps websocket connections to devices (clients), sends them
method calls, collects their results, and exposes an optional Ollama agent that
can call devices from natural-language prompts.

## Run

    pip install -r requirements.txt
    python App.py

Serves on `http://0.0.0.0:8000` (docs at `/docs`). The agent is configured with
the env vars `OLLAMA_HOST`, `OLLAMA_MODEL`, `OLLAMA_THINK` (default `1`) and
`OLLAMA_NUM_CTX` (context window, default `16384`).

## Endpoints

| Endpoint | Purpose |
| --- | --- |
| `WS /ws` | Command channel: device registers, receives commands, sends acks |
| `WS /ws/results` | Result channel: device authenticates, uploads results and files |
| `GET /health` | Liveness check |
| `GET /devices` | List connected devices |
| `POST /send` | Broadcast a `{key, params}` message to all devices |
| `POST /devices/{id}/call` | Call a method on one device; returns when acked |
| `GET /tasks/{request_id}` | Task status and result data |
| `GET /tasks/{request_id}/file` | Download the file a task returned |
| `GET /` | Chat page: prompts, replies, device calls and results |
| `POST /agent/chat` | Prompt the Ollama agent |
| `GET /agent/history/{session_id}` | Chat entries shown on that page |
| `GET /agent/inbox/{session_id}` | Collect final answers given after waiting for devices |
| `POST /agent/stop/{session_id}` | Stop the running job |

Files are saved as `results/<device_id>/<request_id>.<ext>`. When the result of a
call made by the agent arrives, it is shown in the chat. Once every result of a
step is in, the job resumes: the model sees them (images included, so it needs
vision support) and either makes more calls or gives its final answer. A job
has at most 6 device steps, and waits up to 120 s for each.

## Class diagram

```mermaid
classDiagram
    direction TB

    class ConnectionManager {
        +devices list~Device~
        +count int
        +register(websocket, name, description, device_id, token) Device, str
        +authenticate(device_id, token) bool
        +remove(websocket) None
        +is_connected(device_id) bool
        +broadcast(data) int
        +send(device_id, data) bool
        +send_command(device_id, command, timeout) dict
        +resolve_ack(device_id, ack) None
    }
    class Device {
        <<dataclass>>
        +device_id str
        +name str
        +description str
    }
    class TaskStore {
        +add(task) None
        +get(request_id) Task
    }
    class Task {
        <<dataclass>>
        +request_id str
        +device_id str
        +key str
        +status str
        +data Any
        +error str
        +content_type str
        +file_path Path
    }
    class Agent {
        +chat(session_id, prompt) dict
    }
    class WsController {
        <<router>>
        +websocket_endpoint()
    }
    class ResultsController {
        <<router>>
        +results_endpoint()
    }
    class TaskController {
        <<router>>
        +call_device()
        +get_task()
        +get_task_file()
    }
    class SendController {
        <<router>>
        +send()
        +devices()
        +test()
    }
    class AgentController {
        <<router>>
        +chat()
    }
    class HealthController {
        <<router>>
        +health()
    }

    ConnectionManager o-- "*" Device : connected
    TaskStore o-- "*" Task : stores
    WsController ..> ConnectionManager : registers, acks
    ResultsController ..> ConnectionManager : authenticates
    ResultsController ..> TaskStore : completes tasks
    TaskController ..> ConnectionManager : send_command
    TaskController ..> TaskStore : creates tasks
    SendController ..> ConnectionManager : broadcast, devices
    AgentController ..> Agent : chat
    Agent ..> ConnectionManager : list_devices, publish_to_device
```
