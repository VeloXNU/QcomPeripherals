"""Build the board's XPC bootstrap adapter into a separate 22G100 service bundle."""
from pathlib import Path
import argparse
import importlib.util
from vendor_profile import standard_hci
import plistlib
import runpy
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "tools"))
import xnu as hw

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--bluetoothd", type=Path, help="Original 22G100 daemon for standard HCI")
args = parser.parse_args()
profile = standard_hci(args.bluetoothd.read_bytes()) if args.bluetoothd else None
out = root / ("out/service18-hci" if profile else "out/service18-bt")
shutil.copytree(root / "out/service18", out, dirs_exist_ok=True)
binary = out / "bin/QcomBlueTool"
source = root / "drivers/QcaBluetooth/userland/BlueTool.c"
subprocess.run(["xcrun", "--sdk", "iphoneos", "clang", "-target", "arm64e-apple-ios18.0",
                "-O2", "-Wall", "-Wextra", "-Werror", "-fblocks", "-fstack-protector-strong",
                source, "-o", binary], check=True)
subprocess.run(["codesign", "--force", "--sign", "-", "--pagesize", "4096",
                "--identifier", "org.unixnu.bluetooth.BlueTool", binary], check=True)
subprocess.run(["codesign", "--verify", "--strict", binary], check=True)

cache = out / "xpc/launchd.plist"
data = plistlib.loads(cache.read_bytes())
key = "/System/Library/LaunchDaemons/com.apple.BlueTool.plist"
job = data["LaunchDaemons"][key]
if (job["ProgramArguments"] != ["/usr/sbin/BlueTool", "-R"] or job["UserName"] != "mobile"
        or job["MachServices"] != {"com.apple.BlueTool": True}):
    sys.exit("Unexpected Bluetooth bootstrap service")
job["ProgramArguments"][0] = "/usr/libexec/QcomBlueTool"
if profile:
    # Use the same project build/signature checks as the 27 adapter.
    builder = root / "drivers/QcaBluetooth/tools/build-userland.py"
    spec = importlib.util.spec_from_file_location("qbt_userland", builder)
    native = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(native)
    daemon = out / "bin/bluetoothd"
    if daemon.resolve() == args.bluetoothd.resolve():
        sys.exit("Expected a separate source input")
    job = data["LaunchDaemons"]["/System/Library/LaunchDaemons/com.apple.bluetoothd.plist"]
    if (job.get("Program") or job["ProgramArguments"] != ["/usr/sbin/bluetoothd"]
            or job["UserName"] != "mobile" or job["Label"] != "com.apple.bluetoothd"):
        sys.exit("Unexpected Bluetooth daemon job")
    original = native.signature(args.bluetoothd)
    permissions = native.entitlements(args.bluetoothd)
    daemon.write_bytes(profile)
    daemon.chmod(0o755)
    subprocess.run(["codesign", "--force", "--sign", "-", "--pagesize", "4096",
                    "--preserve-metadata=identifier,entitlements,flags", daemon], check=True)
    if (native.signature(daemon)["identifier"] != original["identifier"]
            or native.entitlements(daemon) != permissions):
        sys.exit("Bluetooth daemon metadata changed")
    job["ProgramArguments"][0] = "/usr/libexec/bluetoothd"
cache.write_bytes(plistlib.dumps(data, fmt=plistlib.FMT_BINARY, sort_keys=False))
assert plistlib.loads(cache.read_bytes()) == data
cache.with_suffix(".plist.sig").unlink(missing_ok=True)
scripts = hw.KIMI_STAGE / "core/scripts"
sys.path.insert(0, str(scripts))
support = runpy.run_path(str(scripts / "build-boot-runtime.py"))
sign = support["sign_launchd_cache"](cache)
(out / "cache.cdhash").write_text(sign["cdhash"])
print("22G100 BlueTool bootstrap staged")
