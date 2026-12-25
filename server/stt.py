"""Speech to text for the chat page's voice button, using faster-whisper.

SETTINGS: change the model and where it runs here, or override them with
environment variables before starting the server (no code change needed):

    STT_MODEL         tiny | base | small | medium | large-v3   (add ".en" for
                      English-only versions of the smaller ones, e.g. base.en)
    STT_LANGUAGE      "en", "hi", ... ; empty means detect it from the audio
    STT_DEVICE        cpu | cuda
    STT_COMPUTE_TYPE  int8 (cpu) | float16 (cuda)

The model is downloaded on the first voice request, then kept in memory.
"""

import io
import logging
import os
import threading
import time

STT_MODEL = os.getenv("STT_MODEL", "small")
STT_LANGUAGE = os.getenv("STT_LANGUAGE", "en") or None
STT_DEVICE = os.getenv("STT_DEVICE", "cpu")
STT_COMPUTE_TYPE = os.getenv("STT_COMPUTE_TYPE", "int8")

logger = logging.getLogger("uvicorn.error")

_model = None
_lock = threading.Lock()


def _load():
    global _model
    with _lock:
        if _model is None:
            from faster_whisper import WhisperModel  # slow import, so only when needed

            logger.info(
                "STT: loading model %r (%s, %s); the first run downloads it",
                STT_MODEL,
                STT_DEVICE,
                STT_COMPUTE_TYPE,
            )
            started = time.monotonic()
            _model = WhisperModel(
                STT_MODEL, device=STT_DEVICE, compute_type=STT_COMPUTE_TYPE
            )
            logger.info("STT: model loaded in %.1f s", time.monotonic() - started)
    return _model


def transcribe(audio: bytes) -> str:
    """Blocking: call it from a thread. Accepts webm, mp4, wav, ogg..."""
    model = _load()
    started = time.monotonic()
    segments, info = model.transcribe(
        io.BytesIO(audio),
        language=STT_LANGUAGE,
        vad_filter=True,  # skips silence, which also stops made-up text on quiet clips
        beam_size=5,
    )
    text = " ".join(segment.text.strip() for segment in segments).strip()
    logger.info(
        "STT: %.1f s of audio -> %d chars in %.1f s (language %s)",
        info.duration,
        len(text),
        time.monotonic() - started,
        info.language,
    )
    return text
