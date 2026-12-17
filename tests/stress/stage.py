"""Build test-only iOS clients with standard public frameworks and no entitlements."""
import argparse
import ipaddress
from pathlib import Path
import plistlib
import runpy
import shutil
import subprocess
import sys
import uuid

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "tools"))
import xnu
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("address", type=ipaddress.IPv4Address)
parser.add_argument("session", type=uuid.UUID)
parser.add_argument("--reconnect", action="store_true")
parser.add_argument("--ble-probe", action="store_true", help="build single BleProbe CoreBluetooth diagnostic client")
parser.add_argument("--entitle-daemon", action="store_true", help="sign test client with com.apple.bluetooth.system and TCC allow")
parser.add_argument("--source", type=Path, default=root / "out/service18-hci")
parser.add_argument("--output", type=Path, default=root / "out/service18-load")
args = parser.parse_args()
if args.ble_probe and args.reconnect:
    parser.error("--ble-probe and --reconnect are mutually exclusive")
address, session = args.address, args.session
if not address.is_private or address.is_loopback or address.is_unspecified:
    parser.error("Use the private Windows LAN address")
source, out = args.source.resolve(), args.output.resolve()
if source == out or source in out.parents or out in source.parents:
    parser.error("Use separate, non-overlapping source and output trees")
shutil.copytree(source, out, dirs_exist_ok=True)
binary = out / "bin/QWRadioLoad"
identifier = "org.unixnu.radio.load"
info = dict(CFBundleIdentifier=identifier, CFBundleName="RadioLoad", CFBundleExecutable=binary.name,
            NSBluetoothAlwaysUsageDescription="Transfer synthetic test data with the Windows test host.",
            NSLocalNetworkUsageDescription="Measure Wi-Fi downloads from the Windows test host.")
if args.ble_probe or args.entitle_daemon:
    info["UIBackgroundModes"] = ["bluetooth-central", "bluetooth-peripheral"]
(out / "Info.plist").write_bytes(plistlib.dumps(info))
src_m = Path(__file__).with_name("BleProbe.m" if args.ble_probe else "RadioLoad.m")
subprocess.run(["xcrun","--sdk","iphoneos","clang","-target","arm64e-apple-ios18.0",
    "-O2","-Wall","-Werror","-fobjc-arc","-framework","Foundation","-framework","CoreBluetooth",
    "-Wl,-sectcreate,__TEXT,__info_plist," + str(out / "Info.plist"),
    src_m,"-o",binary], check=True)
codesign_cmd = ["codesign","--force","--sign","-","--pagesize","4096","--identifier",identifier]
if args.entitle_daemon:
    ent = out / "Entitle.plist"
    ent.write_bytes(plistlib.dumps({
        "com.apple.bluetooth.internal": True,
        "com.apple.bluetooth.system": True,
        "com.apple.BTServer.le": True,
        "com.apple.developer.bluetooth-central-background": True,
        "com.apple.developer.bluetooth-central-screen-off-scanning": True,
        "com.apple.private.tcc.allow": ["kTCCServiceBluetoothAlways"],
    }))
    codesign_cmd += ["--entitlements", str(ent)]
codesign_cmd.append(binary)
subprocess.run(codesign_cmd, check=True)
subprocess.run(["codesign","--verify","--strict",binary],check=True)
cache = out / "xpc/launchd.plist"
data = plistlib.loads(cache.read_bytes())
if args.ble_probe:
    name = identifier + ".ble"
    path = "/System/Library/LaunchDaemons/" + name + ".plist"
    assert path not in data["LaunchDaemons"]
    data["LaunchDaemons"][path] = dict(Label=name, UserName="mobile", RunAtLoad=True,
        ProcessType="Background", ProgramArguments=["/usr/libexec/"+binary.name, str(address), str(session)])
else:
    for mode in (0,1):
        name = identifier + (".ble" if mode else ".wifi")
        path = "/System/Library/LaunchDaemons/" + name + ".plist"
        assert path not in data["LaunchDaemons"]
        data["LaunchDaemons"][path] = dict(Label=name, UserName="mobile", RunAtLoad=True,
            ProcessType="Background", ProgramArguments=["/usr/libexec/"+binary.name, str(address),
                str(session), str(uuid.UUID(int=session.int ^ 1)), str(mode)] + (["reconnect"] if args.reconnect else []))
cache.write_bytes(plistlib.dumps(data, fmt=plistlib.FMT_BINARY, sort_keys=False))
cache.with_suffix(".plist.sig").unlink(missing_ok=True)
scripts = xnu.KIMI_STAGE / "core/scripts"
sys.path.insert(0, str(scripts))
support = runpy.run_path(str(scripts / "build-boot-runtime.py"))
(out / "cache.cdhash").write_text(support["sign_launchd_cache"](cache)["cdhash"])
