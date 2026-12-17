"""Compare final 22G100 radio addons, including the signed host selector."""
import plistlib
from pathlib import Path
import struct
import sys
import zlib


def read_addon(folder):
    raw = (folder / "kernel.macho.gpuaddon").read_bytes()
    magic, count, _, size = struct.unpack_from("<8sIIQ", raw)
    assert magic == b"NGPUADD2" and size == len(raw)
    cursor = 24
    files = {}
    for _ in range(count):
        n, mode, length, packed = struct.unpack_from("<IIQQ", raw, cursor)
        cursor += 24
        path = raw[cursor:cursor+n]
        assert path.endswith(b"\0") and b"\0" not in path[:-1]
        name = path[:-1].decode()
        cursor += (n+7) & ~7
        assert name not in files
        data = zlib.decompress(raw[cursor:cursor+packed])
        assert len(data) == length
        files[name] = mode, data
        cursor += (packed+7) & ~7
    assert cursor == size
    return files


if __name__ == "__main__":
    before, after = map(Path, sys.argv[1:3])
    for name in ("kernel.macho", "kernel.macho.adt", "kernel.macho.initrd", "kernel.macho.vroot"):
        assert (before / name).read_bytes() == (after / name).read_bytes()
    a, b = read_addon(before), read_addon(after)
    daemon = "nt01-wifi/bin/bluetoothd"
    cache = "nt01-wifi/xpc/launchd.plist"
    assert set(b) == set(a) | {daemon}
    assert {name for name in a if a[name] != b[name]} == {cache, cache+".sig"}
    assert b[daemon][0] == 0o755
    original = plistlib.loads(a[cache][1])
    job = original["LaunchDaemons"]["/System/Library/LaunchDaemons/com.apple.bluetoothd.plist"]
    assert job["ProgramArguments"] == ["/usr/sbin/bluetoothd"]
    job["ProgramArguments"] = ["/usr/libexec/bluetoothd"]
    assert original == plistlib.loads(b[cache][1])
    assert b[daemon][1] == Path(sys.argv[3]).read_bytes()
    print("Verified signed daemon, one job change, and", len(a)-2, "unchanged addon entries")
