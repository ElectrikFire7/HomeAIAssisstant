import logging
import threading
import time
from typing import Any

from homebot_client import Media, MethodTrigger

MAX_CAMERAS = 4  # indexes tried when none is given
WARMUP_FRAMES = 5  # the first frames are often dark

logger = logging.getLogger(__name__)


class TakePhoto(MethodTrigger):
    """Takes a picture with a camera on this device and sends it back as a JPEG.

    Needs OpenCV: pip install opencv-python

    params (all optional):
        camera: camera index; by default the first one that works
    """

    key = "take_photo"

    def __init__(self) -> None:
        super().__init__()
        self._lock = threading.Lock()  # one capture at a time

    def methodCall(self, params: Any) -> Media:
        logger.info("take_photo: called with %s", params)
        started = time.monotonic()
        import cv2  # here, so the other examples run without OpenCV

        camera = params.get("camera")
        indexes = range(MAX_CAMERAS) if camera is None else [int(camera)]
        with self._lock:
            for index in indexes:
                logger.info("take_photo: trying camera %d", index)
                frame = self._capture(cv2, index)
                if frame is not None:
                    break
            else:
                raise RuntimeError("no camera available")

        ok, jpeg = cv2.imencode(".jpg", frame)
        if not ok:
            raise RuntimeError("could not encode the picture")
        height, width = frame.shape[:2]
        content = jpeg.tobytes()
        logger.info(
            "take_photo: got %dx%d from camera %d, %d KB, took %.1fs",
            width, height, index, len(content) // 1024, time.monotonic() - started,
        )
        return Media(
            content=content,
            content_type="image/jpeg",
            data={"camera": index, "width": width, "height": height},
        )

    @staticmethod
    def _capture(cv2: Any, index: int) -> Any:
        """One frame from the camera, or None if it can't be used."""
        device = cv2.VideoCapture(index)
        try:
            if not device.isOpened():
                logger.warning("take_photo: camera %d could not be opened", index)
                return None
            for _ in range(WARMUP_FRAMES):
                device.read()
            ok, frame = device.read()
            if not ok:
                logger.warning("take_photo: camera %d opened but gave no picture", index)
                return None
            return frame
        finally:
            device.release()  # don't keep the camera light on
