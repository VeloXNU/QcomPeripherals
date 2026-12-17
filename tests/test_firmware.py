"""Offline integration test using pinned Ubuntu firmware, without device access."""
import json
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import zlib

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
from radio_model import RadioModel
from radio_payload import append_firmware, load_file, HEADER, ENTRY

source = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("/lib/firmware")
with TemporaryDirectory() as temp:
    work = Path(temp)
    (work / "chips").symlink_to(root / "chips", target_is_directory=True)
    (work / "models").mkdir()
    (work / "models/test.h").touch()
    (work / "models/test.json").write_text(json.dumps(dict(wifi="qcn9274", bluetooth="wcn6855")))
    model = RadioModel("test", work)
    addon = HEADER.pack(b"NGPUADD2", 0, 0, HEADER.size)
    expected = {}
    for role in ("wifi", "bluetooth"):
        manifest = model.manifest(role)
        folder = source / manifest["directory"]
        addon = append_firmware(addon, manifest, folder)
        for name, spec in manifest["files"].items():
            path = "firmware/" + manifest["directory"] + "/" + name
            expected[path] = load_file(folder, name, spec)
    _, count, _, size = HEADER.unpack_from(addon)
    assert size == len(addon) and count == len(expected)
    offset = HEADER.size
    for _ in range(count):
        length, mode, raw, packed = ENTRY.unpack_from(addon, offset)
        offset += ENTRY.size
        path = addon[offset:offset + length].decode("ascii")
        assert path.endswith(chr(0)) and mode == 0o644
        offset += (length + 7) & ~7
        data = zlib.decompress(addon[offset:offset + packed])
        assert len(data) == raw and data == expected.pop(path[:-1])
        offset += (packed + 7) & ~7
        if path[:-1].endswith("firmware-2.bin"):
            container = data
    assert offset == size and not expected
    print("Five mixed-profile payload files verified")

    file = work / "firmware-2.bin"
    file.write_bytes(container)
    exe = work / "test"
    subprocess.run(["clang++", "-std=c++17", "-fsanitize=address,undefined",
                    root / "core/tests/firmware.cpp", "-o", exe], check=True)
    subprocess.run([exe, file], check=True)
    offset = 16
    seen = set()
    while offset < len(container):
        kind, length = struct.unpack_from("<II", container, offset)
        offset += 8
        if kind in (2, 3, 4):
            assert Path(str(file) + "." + str(kind)).read_bytes() == container[offset:offset + length]
            seen.add(kind)
        offset += (length + 3) & ~3
    assert seen == {2, 3, 4} and offset == len(container)
    print("AMSS, M3 and dual-MAC match the original container byte for byte")
    file.write_bytes(b"bad")
    try:
        load_file(work, file.name, model.manifest("wifi")["files"][file.name])
    except ValueError:
        print("Corrupt firmware rejected")
    else:
        raise AssertionError("invalid firmware accepted")
