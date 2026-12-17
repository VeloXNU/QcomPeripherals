"""Offline crash regression evidence for the original 22G100 daemon."""
import hashlib
import re
import struct
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
daemon = Path(sys.argv[1]).read_bytes()
if hashlib.sha256(daemon).hexdigest() != "646fb2538d86acbf8cf00e97e5093ecf39a55443d2984934a851edfcd675cc55":
    sys.exit("Expected the original 22G100 bluetoothd")
source = (root / "adapters/xnu-11417/bt-product.inc").read_text()
initializer = source.split("char id[] = {")[1].split("}")[0]
product = bytes(int(n, 16) for n in re.findall(r"0x[0-9a-f]{2}", initializer))
assert len(product) == 20 and product == daemon[0x7ed168:0x7ed17c]
assert daemon[0x3ab324:0x3ab328] == bytes.fromhex("e1028052")  # mov w1, #23
assert daemon[0x378c30:0x378c34] == bytes.fromhex("17e042b9")  # ldr w23, [x0, #0x2e0]
log = Path(sys.argv[2]).read_text(errors="replace")
assert re.search(r"bluetoothd\[\d+\] product product-id ok=0.{0,1024}?[a-z]+-ubt bluetoothd: pc=0x[0-9a-f]+c30 [^\n]*x0=0x0 ", log, re.S)
print("22G100 J720 type 23 and null controller crash signature verified")

# Only inspect file-backed offsets in this exact build. These are metadata
# checks, never address inputs to the transport or a running process.

table = 0xa3d118 - 0x7c * 24
for index, expected in {
    0x90: (0x1002, 0x0e10, 0),
    0x5e: (0x0c33, 0x0a40, 7),
    0x5d: (0x0c31, 0x0a20, 1),
    0x7c: (0x0c5b, 0x1208, 1),
}.items():
    assert struct.unpack_from("<HHB", daemon, table + 24 * index + 2) == expected

# Chain slots carry chained-fixup metadata above the image-relative offset.
tail = [struct.unpack_from("<I", daemon, 0x9dec68 + i * 8)[0] for i in range(4)]
assert tail == [0x1d87a8, 0x1d88c0, 0x1d89d4, 0]
assert daemon[0x1d8a00:0x1d8a04] == bytes.fromhex("800f8052")  # descriptor 0x7c
print("22G100 HCI chain and optional command descriptors verified")


def call_target(offset):
    word = struct.unpack_from("<I", daemon, offset)[0]
    assert word >> 26 == 0x25
    return offset + 4 * (((word & 0x3ffffff) ^ 0x2000000) - 0x2000000)


# The model's +0x2e0 field is passed to VSC registration. Type 23
# falls in the first dispatch range, whose handler belongs to bcm_vsc.c.
assert daemon[0x38d3fc:0x38d400] == bytes.fromhex("60e242b9")
assert call_target(0x38d408) == 0x239610
assert call_target(0x239668) == 0x2394b8
limit = (struct.unpack_from("<I", daemon, 0x2394dc)[0] >> 10) & 0xfff
assert 23 - 1 <= limit == 1998
assert call_target(0x2394ec) == 0x1f9f38
assert call_target(0x29028) == 0x512e38
print("22G100 J720 vendor dispatch and stall path verified")


def check_exit(path, offsets, last):
    capture = Path(path).read_text(errors="replace")
    assert f"QW_BT close replies={last[0]} last={last[1]}" in capture
    frames = {}
    for idx, pc in re.findall(r"[a-z]+-ubt bluetoothd: #(\d+) fp=\S+ ret=(0x[0-9a-f]+)", capture):
        frames.setdefault(int(idx), int(pc, 16))
    bases = {frames[i] - offset - 4 for i, offset in offsets.items()}
    assert len(bases) == 1 and bases.pop() % 16384 == 0
    for offset in offsets.values():
        call_target(offset)


if len(sys.argv) == 5:
    check_exit(sys.argv[3], {0: 0x1bfa74, 1: 0x1492d4, 2: 0x50ca78,
                             3: 0x50e328, 4: 0x4eada8, 5: 0x4ea944}, (26, "0c5b"))
    # Frames 2 and 3 are in libdispatch, outside the executable.
    check_exit(sys.argv[4], {0: 0x5f1928, 1: 0x517e68, 4: 0x512f78,
                             5: 0x29028}, (49, "fce2"))
    capture = Path(sys.argv[4]).read_text(errors="replace")
    sequence = dict(re.findall(r"setup #(4[4-9]) vendor=([0-9a-f]{4})", capture))
    assert [sequence[str(i)] for i in range(44, 50)] == [
        "fd3c", "fdfd", "fe6e", "fdda", "fce2", "fce2"
    ]
    print("Distinct startup exits and six vendor replies confirmed")
