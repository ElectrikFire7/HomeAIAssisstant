import asyncio
import logging
from pathlib import Path

from fastapi import APIRouter, HTTPException, Request
from fastapi.responses import FileResponse
from pydantic import BaseModel, Field

import stt
from agent import agent

logger = logging.getLogger("uvicorn.error")
MAX_AUDIO_BYTES = 5 * 1024 * 1024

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


@agent_router.post("/agent/voice/{session_id}")
async def voice(session_id: str, request: Request) -> dict:
    """The request body is a recording. It is turned into text and sent as a prompt."""
    audio = await request.body()
    logger.info(
        "Voice: %d bytes of %s for session %r",
        len(audio),
        request.headers.get("content-type", "unknown type"),
        session_id,
    )
    if not audio:
        raise HTTPException(400, "no audio received")
    if len(audio) > MAX_AUDIO_BYTES:
        raise HTTPException(413, "recording is too long")
    if agent.waiting_for(session_id) is not None:
        raise HTTPException(409, "still working on the last request")

    try:
        text = await asyncio.to_thread(stt.transcribe, audio)
    except Exception as e:  # missing library, bad audio, model download failed
        logger.exception("Voice: transcription failed")
        raise HTTPException(500, f"could not transcribe: {e}")
    logger.info("Voice: heard %r", text)
    if not text:
        raise HTTPException(422, "no speech heard")

    try:
        result = await agent.chat(session_id, text)
    except Exception as e:
        raise HTTPException(503, f"agent error: {e}")
    return {"text": text, **result}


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
