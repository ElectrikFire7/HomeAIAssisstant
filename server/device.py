from dataclasses import dataclass


@dataclass
class Device:
    """A device known to the server."""

    device_id: str
    name: str
    description: str
