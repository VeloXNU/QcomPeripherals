"""Package a locally signed station daemon. Network profiles belong to Settings."""

from pathlib import Path
import plistlib
from station18 import name, stage_station

root = Path(__file__).resolve().parents[2]
out = root / "out/service18"
for sub in ["bin", "etc/wifi", "daemons"]:
    (out / sub).mkdir(parents=True, exist_ok=True)
binary = out / "bin/unixnu-wpa_supplicant"
stage_station(binary)
(out / "etc/wifi/wpa_supplicant.conf").write_text("ap_scan=1\n")
job = dict(
    Label=name,
    ProgramArguments=[
        "/usr/libexec/unixnu-wpa_supplicant",
        "-Dqcom",
        "-ien0",
        "-c/private/var/ngpu/nt01-wifi/etc/wifi/wpa_supplicant.conf",
        "-q",
        "-s",
    ],
    RunAtLoad=True,
    KeepAlive=True,
    ThrottleInterval=10,
    Umask=0o77,
    ProcessType="Background",
)
(out / "daemons" / (name + ".plist")).write_bytes(plistlib.dumps(job))
import hashlib, runpy, sys

source = root / "out/os18/System/Library/xpc/launchd.plist"
if (
    hashlib.sha256(source.read_bytes()).hexdigest()
    != "781df480594f97b95cc1ba3c61e48916ba37676c7d2a2101d13204d57aac0bcf"
):
    sys.exit("Expected 22G100 launchd job dictionary")
sys.path.insert(0, str(root / "tools"))
import xnu as hw

scripts = hw.KIMI_STAGE / "core/scripts"
sys.path.insert(0, str(scripts))
support = runpy.run_path(str(scripts / "build-boot-runtime.py"))
cache = out / "xpc/launchd.plist"
cache.parent.mkdir(exist_ok=True)
cache.with_suffix(".plist.sig").unlink(missing_ok=True)
if len(list((out / "daemons").glob("*.plist"))) != 1:
    sys.exit("Unexpected extra job")
merge = support["merge_launchd_cache"](source, out / "daemons", cache)
assert merge["original_entries_preserved"]
sign = support["sign_launchd_cache"](cache)
(out / "cache.cdhash").write_text(sign["cdhash"])
print("22G100 jobs preserved")
