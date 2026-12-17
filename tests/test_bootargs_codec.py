"""Verify zba1:/zba0: boot-args compression round-trip with the XNU C decoder."""
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
import os
encode_boot_args = None
_candidates = []
if os.environ.get("VELOKIT_ROOT"):
    _candidates.append((Path(os.environ["VELOKIT_ROOT"]), "velokit.bootargs_codec"))
_candidates.extend([
    (ROOT.parent / "VeloKit", "velokit.bootargs_codec"),
    (ROOT.parent / "nt01-kit", "kit.bootargs_codec"),
])
for _root, _mod in _candidates:
    if _root.is_dir():
        sys.path.insert(0, str(_root))
        try:
            encode_boot_args = __import__(_mod, fromlist=["encode_boot_args"]).encode_boot_args
            break
        except ImportError:
            sys.path.pop(0)
if encode_boot_args is None:
    print("SKIP: VeloKit / nt01-kit not present for zba1 boot-args codec round-trip test")
    sys.exit(0)

C_HARNESS = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "BootArgsCodec.h"

int main(void) {
    char wire[NT01_BOOTARGS_MAX_WIRE];
    char out[NT01_BOOTARGS_MAX_EXPANDED];
    char expected[NT01_BOOTARGS_MAX_EXPANDED];
    size_t elen = 0, out_len = 0;

    /* 1. Plain passthrough */
    int rc = nt01_bootargs_expand("debug=0x14e serial=3", out, sizeof(out), &out_len);
    assert(rc == NT01_ZBA_PLAIN);

    /* 2. Decode wire from stdin, compare against expected stdin line 2 */
    if (!fgets(wire, sizeof(wire), stdin)) return 2;
    if (!fgets(expected, sizeof(expected), stdin)) return 3;
    wire[strcspn(wire, "\r\n")] = '\0';
    expected[strcspn(expected, "\r\n")] = '\0';
    elen = strlen(expected);

    rc = nt01_bootargs_expand(wire, out, sizeof(out), &out_len);
    if (rc != NT01_ZBA_EXPANDED || out_len != elen || strcmp(out, expected) != 0) {
        fprintf(stderr, "rc=%d out_len=%zu elen=%zu\n", rc, out_len, elen);
        return 4;
    }

    /* 3. Corrupt last character -> must reject */
    size_t wlen = strlen(wire);
    wire[wlen - 1] = (wire[wlen - 1] == '0') ? '1' : '0';
    rc = nt01_bootargs_expand(wire, out, sizeof(out), &out_len);
    assert(rc < 0);
    return 0;
}
"""

sample_long = (
    "debug=0x14e autoreset=180 use_contiguous_hint=0 kt_fixed_zones=120 pgz=0 "
    "-no_slto_panic smp=1 armcpu-spi-ipi=1 armcpu-self-ipi=1 armcpu-edge=1 "
    "timebase-hz=24000000 native-source-storage=1 native-ufs-root=1 native-ufs-wait=1 "
    "storage-probe=1 qcom-usb-debug=1 qcom-usb-ctl=1 data-persist=2 lite=1 no-lc=1 "
    "usblink=1 vc-text=0 vsync=120 vsync-fixed=1 offline-legacy-unit-scale=2 "
    "gpu-addon=1 offline-mobile-graphics-load=1 offline-legacy-register=1 "
    "offline-legacy-phase=4 offline-legacy-gop=1 offline-legacy-pm=1 "
    "offline-legacy-validate=1 offline-legacy-transfer=1 offline-legacy-retire=1 "
    "nt01-gmu-start=1 vsync=144 fb-gpu=1 fb-bgra=1 dpu-scanout=2 nt01-gpu-llcc=1 "
    "nt01-gx-lvl=12 ca-triple-buffer=1 cpufreq=4 cpufreq-x4-turbo=1 touch=4 "
    "nt01-live-touch=1 buttons=1 offline-key-events=1 aks=1 aks-sls=3 "
    "kern.maxvnodes=65536 native-ufs-spin-us=150 gpu-purge=0 metal-flow=6 "
    "nt01-gpu-owbwa=1 allow-root-hash-mismatch=1 nt01-amx-cap=1 "
    "nt01-jetsam-floor-mb=96 nt01-gpu-pace=0 qcom-ufs-ra-mib=0 "
    "nt01-preheat-min=32768 nt01-wifi=1 -bt adsp=3 qp-aw=1"
)
assert len(sample_long) > 1024
wire = encode_boot_args(sample_long)
assert wire.startswith("zba1:") and len(wire) < 1024

with TemporaryDirectory() as tmp:
    t = Path(tmp)
    harness = t / "harness.c"
    harness.write_text(C_HARNESS)
    exe = t / "bootargs_test"
    subprocess.run(
        [
            "clang",
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fsanitize=address,undefined",
            "-I" + str(ROOT / "adapters/xnu-11417"),
            str(ROOT / "adapters/xnu-11417/BootArgsCodec.c"),
            str(harness),
            "-o",
            str(exe),
        ],
        check=True,
    )
    subprocess.run(
        [str(exe)],
        input=wire + "\n" + sample_long + "\n",
        text=True,
        check=True,
    )
print(f"PASS bootargs codec roundtrip: plain={len(sample_long)} wire={len(wire)}")
