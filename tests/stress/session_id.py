"""Public BLE discovery label. A short code conveys no authorization."""
import uuid


def session_uuid(text):
    if len(text) == 8 and text.isascii() and text.isdecimal():
        text = "3c24c7cd-3837-48f6-b301-10aa" + text
    return uuid.UUID(text)
