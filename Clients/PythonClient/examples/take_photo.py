import threading
from typing import Any

from homebot_client import Media, MethodTrigger

MAX_CAMERAS = 4  # indexes tried when none is given
WARMUP_FRAMES = 5  # the first frames are often dark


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
        import cv2  # here, so the other examples run without OpenCV

        camera = params.get("camera")
        indexes = range(MAX_CAMERAS) if camera is None else [int(camera)]
        with self._lock:
            for index in indexes:
                frame = self._capture(cv2, index)
                if frame is not None:
                    break
            else:
                raise RuntimeError("no camera available")

        ok, jpeg = cv2.imencode(".jpg", frame)
        if not ok:
            raise RuntimeError("could not encode the picture")
        height, width = frame.shape[:2]
        return Media(
            content=jpeg.tobytes(),
            content_type="image/jpeg",
            data={"camera": index, "width": width, "height": height},
        )

    @staticmethod
    def _capture(cv2: Any, index: int) -> Any:
        """One frame from the camera, or None if it can't be used."""
        device = cv2.VideoCapture(index)
        try:
            if not device.isOpened():
                return None
            for _ in range(WARMUP_FRAMES):
                device.read()
            ok, frame = device.read()
            return frame if ok else None
        finally:
            device.release()  # don't keep the camera light on
