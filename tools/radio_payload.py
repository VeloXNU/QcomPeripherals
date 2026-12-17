"""Stage the selected radio's pinned files without repacking existing entries."""
import hashlib
import struct
import subprocess
import zlib

HEADER = struct.Struct("<8sIIQ")
ENTRY = struct.Struct("<IIQQ")


def load_file(source, name, spec):
    path = source / name
    if path.is_file():
        data = path.read_bytes()
    else:
        compressed = source / (name + ".zst")
        if not compressed.is_file():
            raise FileNotFoundError(path)
        data = subprocess.check_output(["zstd", "-dc", str(compressed)])
    if len(data) != spec["bytes"] or hashlib.sha256(data).hexdigest() != spec["sha256"]:
        raise ValueError(f"Invalid firmware: {name}")
    return data


def append_firmware(payload, manifest, source):
    magic, count, flags, total = HEADER.unpack_from(payload)
    if magic != b"NGPUADD2" or total != len(payload):
        raise ValueError("Invalid addon")
    body = bytearray(payload[HEADER.size:])
    directory = manifest["directory"]
    for name, spec in manifest["files"].items():
        path = f"firmware/{directory}/{name}".encode("ascii") + b"\0"
        if path in body:
            raise ValueError(f"Duplicate firmware: {name}")
        raw = load_file(source, name, spec)
        packed = zlib.compress(raw, 9)
        body += ENTRY.pack(len(path), 0o644, len(raw), len(packed))
        for block in (path, packed):
            body += block + bytes(-len(block) % 8)
        count += 1
    return HEADER.pack(magic, count, flags, len(body) + HEADER.size) + body
