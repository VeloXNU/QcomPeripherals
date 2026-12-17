"""Build a 22G100 standard-HCI vendor capability profile for a local staging copy.

Select standard scan dispatch and reapply advertising addresses. The
model object, platform identity, controller startup and HCI stay unchanged.
This produces an intermediate, not an installable or signed service.
"""
import argparse
import hashlib
from pathlib import Path
import struct

ORIGINAL = "646fb2538d86acbf8cf00e97e5093ecf39a55443d2984934a851edfcd675cc55"
ADV_ADDRESS_CACHED = 0x24d688
FAMILY_LOAD = 0x38bd2c
# Independent options initialized outside the VSC table. Preserve native
# extended vs legacy selection (0x27068c) and all HCI completion callbacks.
SCAN_OPTIONS = {
    0x50c780: 0xaa1803e0,  # enhanced vendor enable -> 0x2706e4
    0x50c788: 0xb9400fe0,  # vendor post-enable hook -> 0x2706f0
    0x50c790: 0xaa1603e0,  # LP core statistics -> 0x2706fc
    0x50c798: 0xb94017e0,  # vendor parameters -> 0x270710
}


def standard_hci(image):
    if hashlib.sha256(image).hexdigest() != ORIGINAL:
        raise ValueError("Expected the original arm64e 22G100 bluetoothd")
    # The VSC initializer uses a local family selector. Family zero leaves
    # both arrays empty; do not change the stored chipset used by bootstrap.
    if struct.unpack_from("<III", image, FAMILY_LOAD) != (0xb942e014, 0x9102a013, 0x51000696):
        raise ValueError("Unrecognized VSC capability initializer")
    result = bytearray(image)
    struct.pack_into("<I", result, FAMILY_LOAD, 0x52800014)  # mov w20, #0
    for offset, expected in SCAN_OPTIONS.items():
        if struct.unpack_from("<I", image, offset)[0] != expected:
            raise ValueError("Unrecognized scan capability initializer")
        struct.pack_into("<I", result, offset, 0x52800000)  # mov w0, #0
    # Like the 27 adapter, resubmit after scan-response setup. Refresh
    # caches the address before the controller confirms that the set exists.
    if struct.unpack_from("<I", image, ADV_ADDRESS_CACHED)[0] != 0x54000320:
        raise ValueError("Unrecognized advertising address cache check")
    struct.pack_into("<I", result, ADV_ADDRESS_CACHED, 0xd503201f)
    return bytes(result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    result = standard_hci(args.source.read_bytes())
    with args.output.open("xb") as file:
        file.write(result)
    print("22G100 standard HCI intermediate", hashlib.sha256(result).hexdigest())
