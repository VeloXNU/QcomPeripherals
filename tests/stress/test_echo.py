"""Exercise the iOS C encoder against Windows packet logic, without RF."""
import ctypes
from pathlib import Path
import subprocess
import tempfile
from gatt_round import RoundTrip
from test_gatt_round import Request

def test_echo():
    with tempfile.TemporaryDirectory() as tmp:
        lib = Path(tmp) / "test.so"
        subprocess.run(["clang", "-std=c11", "-shared", "-fPIC", "-Wall", "-Werror",
                        "-I", str(Path(__file__).resolve().parent), "-o", lib, "-xc", "-"],
                       input=b'''#include "RadioEcho.h"
    int echo(const uint8_t *v, size_t n, uint32_t seq, uint8_t *out) {
        return radio_echo(v,n,seq,out);
    }
    ''', check=True)
        echo = ctypes.CDLL(str(lib)).echo
        echo.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_uint32, ctypes.c_void_p]
        echo.restype = ctypes.c_int
        out = ctypes.create_string_buffer(20)
        server = RoundTrip()
        for n in range(1024):
            fragments = []
            mtu = (22, 32, 64, 127, 128, 512)[n % 6]
            for offset in range(0, 128, mtu):
                request = Request(offset, mtu)
                server.read(request, bytes)
                fragments.append(request.response)
            value = b"".join(fragments)
            assert not echo(value, 127, n, out)
            assert not echo(value, 128, n+1, out)
            corrupt = bytearray(value)
            corrupt[4 + n % 108] ^= 1
            assert not echo(bytes(corrupt), 128, n, out)
            assert echo(value, 128, n, out)
            write = Request(value=out.raw)
            server.write(write)
            assert write.response is True
        assert server.writes == server.completed_reads == 1024 and server.bad == 0
        print("1024 in-memory C/Python exchanges verified including fragmented reads")


if __name__ == "__main__":
    test_echo()
