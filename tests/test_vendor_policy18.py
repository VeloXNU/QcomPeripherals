"""Execute the 22G100 VSC selector and pending-bit decisions offline.

Supply the original daemon as a read-only input. Compare stock and generated
capability selectors while holding the stored model identity constant.
"""
import hashlib
import struct
import sys
from pathlib import Path
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM
from unicorn import arm64_const as reg

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "adapters/xnu-11417"))
from vendor_profile import standard_hci, FAMILY_LOAD

binary = Path(sys.argv[1]).read_bytes()
if hashlib.sha256(binary).hexdigest() != "646fb2538d86acbf8cf00e97e5093ecf39a55443d2984934a851edfcd675cc55":
    sys.exit("Expected original 22G100 bluetoothd")


candidate = standard_hci(binary)
restored = bytearray(candidate)
for offset in (FAMILY_LOAD, 0x24d688, 0x50c780, 0x50c788, 0x50c790, 0x50c798):
    restored[offset:offset+4] = binary[offset:offset+4]
assert restored == binary
try:
    standard_hci(candidate)
except ValueError:
    pass
else:
    raise AssertionError("already modified input accepted")


if len(sys.argv) == 3:
    # The linker metadata and signature may differ after signing.
    staged = Path(sys.argv[2]).read_bytes()
    assert staged[0x4000:0x9d0000] == candidate[0x4000:0x9d0000]
    candidate = staged


def exercise(base, standard_only):
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.mem_map(base, 0xb00000)
    u.mem_write(base, candidate if standard_only else binary)
    obj = base + 0xb01000
    state = obj + 0x1000
    u.mem_map(obj, 0x3000)
    u.mem_write(obj + 0x2e0, struct.pack("<I", 23))
    u.mem_write(base + 0xa3af40, struct.pack("<Qq", state, -1))
    u.mem_write(state + 0x38, struct.pack("<I", 1))
    support, pending, count = obj + 0xa8, obj + 0x1c4, 0x11c

    def execute(start, end):
        u.emu_start(base + start, base + end, count=128)
        assert u.reg_read(reg.UC_ARM64_REG_PC) == base + end

    def select():
        u.mem_write(support, b"\xff" * (count * 2))
        u.reg_write(reg.UC_ARM64_REG_X0, obj)
        u.reg_write(reg.UC_ARM64_REG_X21, obj)
        execute(0x38bd28, 0x38bd40)
        assert u.reg_read(reg.UC_ARM64_REG_X20) == (0 if standard_only else 23)
        # Model the external zero-fill call using its actual arguments.
        assert u.reg_read(reg.UC_ARM64_REG_X0) == support
        assert u.reg_read(reg.UC_ARM64_REG_X1) == count * 2
        u.mem_write(support, bytes(count * 2))
        # For type 23 stop at the first external model query; the first
        # vendor flags are already set. For standard HCI reach the log loop.
        execute(0x38bd44, 0x38d0f0 if standard_only else 0x38bdc4)
        assert u.mem_read(obj + 0x2e0, 4) == struct.pack("<I", 23)

    def check(index, enabled):
        u.reg_write(reg.UC_ARM64_REG_SP, obj + 0x2f00)
        u.reg_write(reg.UC_ARM64_REG_X0, obj)
        u.reg_write(reg.UC_ARM64_REG_X1, index)
        # Model the stack-cookie import and a disabled external log sink.
        u.mem_write(base + 0x9d6cc8, struct.pack("<Q", state + 0x80))
        execute(0x228bc, 0x229e4 if enabled else 0x229a0)
        if not enabled:
            u.reg_write(reg.UC_ARM64_REG_W0, 0)
            u.emu_start(base + 0x229a4, base + 0x229e4, count=1)
            assert u.reg_read(reg.UC_ARM64_REG_PC) == base + 0x229e4
        execute(0x229e4, 0x22a18)
        assert u.reg_read(reg.UC_ARM64_REG_W0) == int(enabled)
        assert u.mem_read(pending + index, 1) == bytes([int(enabled)])

    select()
    if not standard_only:
        check(3, True)
        return
    for i in range(count):
        check(i, False)
    assert u.mem_read(support, count * 2) == bytes(count * 2)


for slide in (0, 0x2670000):
    for standard in (False, True):
        exercise(0x100000000 + slide, standard)
print("22G100: J720 identity preserved, 284 VSC gates declined at two slides (generated selector)")


def scan_routes(base):
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.ctl_set_cpu_model(reg.UC_CPU_ARM64_MAX)
    u.mem_map(base, 0xb00000)
    u.mem_write(base, candidate)
    sp = base + 0xaf0000
    u.reg_write(reg.UC_ARM64_REG_SP, sp)
    u.reg_write(reg.UC_ARM64_REG_X29, sp + 0x200)

    def run(start, stop):
        u.emu_start(base + start, base + stop, count=128)
        assert u.reg_read(reg.UC_ARM64_REG_PC) == base + stop, hex(start)

    for mask in range(32):
        # Seed both optional vendor flags and both inputs to native HCI selection.
        for n, r in enumerate((reg.UC_ARM64_REG_W21, reg.UC_ARM64_REG_W22,
                               reg.UC_ARM64_REG_W24)):
            u.reg_write(r, (mask >> n) & 1)
        u.mem_write(sp + 0x14, struct.pack('<I', mask >> 3))
        u.mem_write(sp + 12, struct.pack("<I", mask >> 4))
        run(0x50c774, 0x50c7a8)
        extended = bool(mask & 3)
        assert u.mem_read(base + 0xa54a03, 4) == bytes((0, 0, 0, extended))
        assert u.mem_read(base + 0xa54a09, 1) == bytes(1)
        for start, stop, enable in ((0x8bc44, 0x8be20, None),
                                    (0x85f90, 0x86180, None),
                                    (0x91a44, 0x91b38, 1),
                                    (0x7372c, 0x73804, 0)):
            u.reg_write(reg.UC_ARM64_REG_X10, base + 0xa549b8)
            run(start, stop)
            if enable is None:
                # Execute the actual success callback chosen by the parameter
                # builder all the way to the next command submission.
                callback = u.reg_read(reg.UC_ARM64_REG_X1) & ((1 << 48) - 1)
                assert callback == base + (0x8ccd0 if start == 0x8bc44 else 0x91a14)
            index = u.reg_read(reg.UC_ARM64_REG_W0)
            opcode = struct.unpack_from('<H', candidate, 0xa3d118 + (index - 124)*24 + 2)[0]
            assert opcode == (0x2041 if extended else 0x200b) + int(enable is not None)
            if enable is not None:
                assert u.mem_read(sp, 1)[0] == enable
            else:
                u.reg_write(reg.UC_ARM64_REG_W0, 0)
                run(callback - base, 0x91b38)
                assert u.reg_read(reg.UC_ARM64_REG_W0) == (0xd8 if extended else 0xac)
                frame = u.reg_read(reg.UC_ARM64_REG_SP)
                assert u.mem_read(frame, 1) == bytes([1])
                # Follow the controller enable completion all the way back
                # to the upper layer. A successful 0x2042 alone is insufficient.
                complete = u.reg_read(reg.UC_ARM64_REG_X1) & ((1 << 48) - 1)
                assert complete == base + 0x91d64
                u.mem_write(base + 0xa549b8, struct.pack("<Q", base + 0x1234))
                u.mem_write(base + 0xa54a02, bytes([1]))
                u.reg_write(reg.UC_ARM64_REG_W0, 0)
                run(complete - base, 0x270af8)
                assert u.reg_read(reg.UC_ARM64_REG_X2) == base + 0x1234
                assert u.reg_read(reg.UC_ARM64_REG_W0) == 0
                assert u.mem_read(base + 0xa54a02, 1) == bytes(1)
                u.reg_write(reg.UC_ARM64_REG_SP, sp)
                u.reg_write(reg.UC_ARM64_REG_X29, sp + 0x200)


for slide in (0, 0x2670000):
    scan_routes(0x100000000 + slide)
print('22G100: 256 scan dispatch checks and 128 enable completions passed (parameters, reconfigure, enable, disable)')


def advertising_address(base, image, stock):
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.ctl_set_cpu_model(reg.UC_CPU_ARM64_MAX)
    u.mem_map(base, 0xb00000)
    u.mem_write(base, image)
    state = base + 0xa4eb80
    u.mem_write(state, bytes([5, 1, 3, 7, 8, 9, 11]))
    address = bytes.fromhex("01 55 44 33 22 11 c0")

    def run(start, stop):
        u.reg_write(reg.UC_ARM64_REG_SP, base + 0xaf0000)
        u.emu_start(base + start, base + stop, count=96)
        assert u.reg_read(reg.UC_ARM64_REG_PC) == base + stop
        if stop == 0x24ad9c:
            assert u.reg_read(reg.UC_ARM64_REG_W0) == 0xcb
            handle, ptr = struct.unpack("<QQ", u.mem_read(u.reg_read(reg.UC_ARM64_REG_SP), 16))
            assert handle == (3, 7, 8, 9, 11)[slot]
            assert u.mem_read(ptr, 6) == address[1:]

    for slot in (0, 1, 4):
        src = base + 0xa4a9b8 + slot * 0xd28 + 0xd0e
        cache = state + 13 + slot * 7
        u.mem_write(src, address)
        u.mem_write(state + 12, bytes([slot]))
        u.reg_write(reg.UC_ARM64_REG_X0, src)
        u.reg_write(reg.UC_ARM64_REG_X1, slot)
        u.reg_write(reg.UC_ARM64_REG_X2, 0)
        run(0x24ad2c, 0x24ad9c)
        # No controller completion yet. Equality alone cannot prove success.
        assert u.mem_read(cache, 7) == address
        for same in (True, False):
            if not same:
                u.mem_write(cache, bytes(7))
            u.reg_write(reg.UC_ARM64_REG_X0, 0)
            run(0x24d5b8, 0x24d6ec if stock and same else 0x24ad9c)
        u.reg_write(reg.UC_ARM64_REG_X0, 1)
        run(0x24d5b8, 0x24d5e4)


for slide in (0, 0x2670000):
    advertising_address(0x100000000 + slide, binary, True)
    advertising_address(0x100000000 + slide, candidate, False)
print("22G100: advertising address cache, handle mapping and error branch passed")


def completion_control(base):
    """Compare optional post-enable calls with a real scan-enable error."""
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.ctl_set_cpu_model(reg.UC_CPU_ARM64_MAX)
    u.mem_map(base, 0xb00000)
    u.mem_write(base, candidate)
    sp = base + 0xaf0000

    def run(start, stop):
        u.emu_start(base + start, base + stop, count=256)
        assert u.reg_read(reg.UC_ARM64_REG_PC) == base + stop

    # Replay the previous profile with optional hooks enabled. Stop before
    # external vendor dispatch; do not synthesize controller responses.
    for hook, stop in ((0xa54a09, 0x91db0), (0xa54a04, 0x270b24)):
        u.mem_write(base + 0xa54a04, bytes(7))
        u.mem_write(base + hook, bytes([1]))
        u.reg_write(reg.UC_ARM64_REG_SP, sp)
        u.reg_write(reg.UC_ARM64_REG_W0, 0)
        run(0x91d64, stop)
        if stop == 0x270b24:
            assert u.reg_read(reg.UC_ARM64_REG_X1) == 0
            assert u.reg_read(reg.UC_ARM64_REG_X2) & ((1 << 48) - 1) == base + 0x270b34

    # Feed a rejected LP-core statistics request through the previous
    # parser and callback. This must select the stop handler, not success.
    u.mem_write(base + 0xa549c8, struct.pack("<QQ", base + 0x1234, 42))
    u.reg_write(reg.UC_ARM64_REG_SP, sp)
    u.reg_write(reg.UC_ARM64_REG_W0, 1)
    u.reg_write(reg.UC_ARM64_REG_X1, base + 0x270b34)
    run(0x1eb9e0, 0x1eba20)
    u.reg_write(reg.UC_ARM64_REG_W0, 0)
    run(0x1eba24, 0x1ebc1c)
    assert u.reg_read(reg.UC_ARM64_REG_X13) == base + 0x270b34
    assert u.reg_read(reg.UC_ARM64_REG_W0) == 1
    run(0x270b34, 0x270b78)
    u.reg_write(reg.UC_ARM64_REG_W0, 0)
    run(0x270b7c, 0x270bc0)
    assert u.reg_read(reg.UC_ARM64_REG_X22) == base + 0x1234
    assert u.reg_read(reg.UC_ARM64_REG_W0) == 1

    # Controller enable failure must still reach the stop callback unchanged.
    u.mem_write(base + 0xa54a04, bytes(7))
    u.mem_write(base + 0xa549c8, struct.pack("<QQ", base + 0x1234, 42))
    u.reg_write(reg.UC_ARM64_REG_SP, sp)
    u.reg_write(reg.UC_ARM64_REG_W0, 12)
    run(0x91d64, 0x2709e8)
    u.reg_write(reg.UC_ARM64_REG_W0, 0)  # external logging disabled
    run(0x2709ec, 0x270a40)
    assert u.reg_read(reg.UC_ARM64_REG_X22) == base + 0x1234
    assert u.reg_read(reg.UC_ARM64_REG_W0) == 12
    assert u.reg_read(reg.UC_ARM64_REG_X1) == 42


for slide in (0, 0x2670000):
    completion_control(0x100000000 + slide)
print("22G100: optional scan hooks reproduced, controller error propagation preserved")
