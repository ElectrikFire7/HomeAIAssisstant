# HomeBot

A small system for controlling devices from one place. Devices run a client that
connects to a central server over websockets; the server sends them named method
calls (`key` + `params`) and collects the results, including files.

- **[server/](server/README.md)**: FastAPI server. Tracks connected devices, exposes a REST API to call them and fetch results, and includes an optional local Ollama agent that turns natural-language prompts into device calls.
- **[Clients/PythonClient/](Clients/PythonClient/README.md)**: Python client library. Subclass `MethodTrigger`, register it, and the client handles connecting, reconnecting and returning results.

```
REST / agent prompt --> server --(websocket)--> device client --> your method
                          ^                                          |
                          +------------- result / file --------------+
```

## Requirements

- Python 3.10+
- [Ollama](https://ollama.com) running locally, only needed for the agent (`POST /agent/chat`). The default model is `qwen3.5:9b`, so run `ollama pull qwen3.5:9b`. Override with the `OLLAMA_HOST` and `OLLAMA_MODEL` env vars. The rest of the server works without Ollama.

## Quick start

    cd server && pip install -r requirements.txt && python App.py
    cd Clients/PythonClient && pip install . && python ExampleClient.py

Then prompt the agent (needs Ollama):

    curl -X POST http://127.0.0.1:8000/agent/chat -H "Content-Type: application/json" -d '{"prompt": "Print hello on the example device"}'

The agent finds the connected device and calls its `print_message` method. Interactive API docs are at `http://127.0.0.1:8000/docs`.
