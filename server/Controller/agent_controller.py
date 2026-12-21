from pathlib import Path

from fastapi import APIRouter, HTTPException
from fastapi.responses import FileResponse
from pydantic import BaseModel, Field

from agent import agent

agent_router = APIRouter(tags=["agent"])

CHAT_PAGE = Path(__file__).resolve().parent.parent / "static" / "chat.html"


class ChatRequest(BaseModel):
    prompt: str = Field(min_length=1)
    session_id: str = "default"


@agent_router.post("/agent/chat")
async def chat(request: ChatRequest) -> dict:
    """Send a prompt to the Ollama agent; it may publish to devices via tools."""
    try:
        return await agent.chat(request.session_id, request.prompt)
    except Exception as e:  # Ollama down, model missing, etc.
        raise HTTPException(503, f"agent error: {e}")


@agent_router.get("/agent/inbox/{session_id}")
async def inbox(session_id: str) -> list[dict]:
    """Final answers given after waiting for devices. Each is returned only once."""
    return agent.collect(session_id)


@agent_router.get("/agent/history/{session_id}")
async def history(session_id: str, after: int = 0) -> dict:
    """Chat entries for the page, from position `after`."""
    return {
        "server": agent.instance_id,
        "entries": agent.transcript(session_id, max(after, 0)),
        "waiting": agent.waiting_for(session_id),
    }


@agent_router.post("/agent/stop/{session_id}")
async def stop(session_id: str) -> dict:
    """Stop the session's running job."""
    return {"stopped": agent.stop(session_id)}


@agent_router.get("/", include_in_schema=False)
async def chat_page() -> FileResponse:
    return FileResponse(CHAT_PAGE)
