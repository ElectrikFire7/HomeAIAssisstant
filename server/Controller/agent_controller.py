from fastapi import APIRouter, HTTPException
from pydantic import BaseModel, Field

from agent import agent

agent_router = APIRouter(tags=["agent"])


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
    """The agent's replies to results that arrived. Each is returned only once."""
    return agent.collect(session_id)
