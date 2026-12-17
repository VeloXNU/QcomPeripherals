from pathlib import Path
from service18_paths import service_paths
import argparse
import struct, zlib, subprocess, sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root.parent / "nt01-ipados18/scripts"))
import pack_m2a_addon_22G100 as addon

base = root.parent / "nt01-ipados18/hw/wp-linear/quad-build/verified/payloads"
parser = argparse.ArgumentParser()
variant = parser.add_mutually_exclusive_group()
variant.add_argument("--qca-bootstrap", action="store_true")
variant.add_argument("--standard-hci", action="store_true")
parser.add_argument("--load-test", action="store_true", help="include only in a temporary radio load test")
parser.add_argument("--audio-hal", type=Path, help="include signed QcomAudio.driver HAL bundle")
parser.add_argument("--bt-audio-hal", type=Path, help="include stock Apple BTAudioHALPlugin.driver HAL bundle")
parser.add_argument("--sensor-addon", type=Path, help="include verified sensors/* inputs from an NGPUADD2 archive")
parser.add_argument("--service-dir", type=Path, help="Use a separately staged service tree")
options = parser.parse_args()
if options.load_test and not options.standard_hci:
    parser.error("--load-test requires --standard-hci")
bootstrap = options.qca_bootstrap or options.standard_hci
service, out = service_paths(root, options)
binary = service / "bin/unixnu-wpa_supplicant"
src = (root / "out/22G100/addon.bin").read_bytes()
if not binary.is_file():
    sys.exit("Missing staged supplicant")
hal_files = []
hal_execs = []
if options.audio_hal:
    hal_dir = options.audio_hal.resolve()
    hal_bin = hal_dir / "QcomAudio"
    hal_plist = hal_dir / "Info.plist"
    hal_sig = hal_dir / "_CodeSignature/CodeResources"
    if not hal_bin.is_file() or not hal_plist.is_file() or not hal_sig.is_file():
        sys.exit(f"Incomplete QcomAudio.driver HAL bundle: {hal_dir}")
    hal_execs.append(hal_bin)
    hal_files += [(hal_bin, "audio/QcomAudio.driver/QcomAudio", 0o755),
                  (hal_plist, "audio/QcomAudio.driver/Info.plist", 0o644),
                  (hal_sig, "audio/QcomAudio.driver/_CodeSignature/CodeResources", 0o644)]
if options.bt_audio_hal:
    bt_dir = options.bt_audio_hal.resolve()
    bt_bin = bt_dir / "BTAudioHALPlugin"
    bt_plist = bt_dir / "Info.plist"
    bt_loctable = bt_dir / "SpatialAudio.loctable"
    bt_sig = bt_dir / "_CodeSignature/CodeResources"
    if not all(p.is_file() for p in (bt_bin, bt_plist, bt_loctable, bt_sig)):
        sys.exit(f"Incomplete BTAudioHALPlugin.driver HAL bundle: {bt_dir}")
    hal_execs.append(bt_bin)
    hal_files += [(bt_bin, "audio/BTAudioHALPlugin.driver/BTAudioHALPlugin", 0o755),
                  (bt_plist, "audio/BTAudioHALPlugin.driver/Info.plist", 0o644),
                  (bt_loctable, "audio/BTAudioHALPlugin.driver/SpatialAudio.loctable", 0o644),
                  (bt_sig, "audio/BTAudioHALPlugin.driver/_CodeSignature/CodeResources", 0o644)]
out.mkdir(parents=True, exist_ok=True)
nt01_execs = [binary]
if bootstrap:
    nt01_execs.append(service / "bin/QcomBlueTool")
if options.standard_hci:
    nt01_execs.append(service / "bin/bluetoothd")
if options.load_test:
    nt01_execs.append(service / "bin/QWRadioLoad")
executables = nt01_execs + hal_execs
hashes = [addon.extract_cdhash(f) for f in executables]
trust = out / "service.trustcache"
subprocess.run(
    [
        sys.executable,
        addon.APPEND_PY,
        base / "kernel.macho.trustcache",
        trust,
        *hashes,
        (service / "cache.cdhash").read_text(),
    ],
    check=True,
)
for digest in hashes:
    addon.verify_trust(trust, digest)
addon.verify_trust(trust, (service / "cache.cdhash").read_text())
magic, count, flags, size = struct.unpack_from("<8sIIQ", src)
assert magic == b"NGPUADD2" and size == len(src)
body = bytearray(src[24:])
entries = [
    (
        f,
        "nt01-wifi/" + f.relative_to(service).as_posix(),
        0o755 if f in executables else 0o644,
    )
    for f in [
        *nt01_execs,
        service / "xpc/launchd.plist",
        service / "xpc/launchd.plist.sig",
        service / "daemons/org.unixnu.wifi.supplicant.plist",
        service / "etc/wifi/wpa_supplicant.conf",
    ]
] + hal_files
for f, rel, mode in entries:
    name = rel.encode() + b"\0"
    raw = f.read_bytes()
    packed = zlib.compress(raw, 9)
    assert zlib.decompress(packed) == raw
    body += (
        struct.pack(
            "<IIQQ", len(name), mode, len(raw), len(packed)
        )
        + addon.pad8(name)
        + addon.pad8(packed)
    )
    count += 1
if options.sensor_addon:
    sdata = options.sensor_addon.resolve().read_bytes()
    smagic, scount, _, ssize = struct.unpack_from("<8sIIQ", sdata, 0)
    if smagic != b"NGPUADD2" or ssize != len(sdata):
        sys.exit(f"Invalid sensor NGPUADD2 archive: {options.sensor_addon}")
    pos = 24
    sensor_names = set()
    for _ in range(scount):
        nlen, smode, rlen, plen = struct.unpack_from("<IIQQ", sdata, pos)
        pos += 24
        sname = sdata[pos : pos + nlen].rstrip(b"\0").decode()
        pos += (nlen + 7) & ~7
        spacked = sdata[pos : pos + plen]
        pos += (plen + 7) & ~7
        if not sname.startswith("sensors/"):
            continue
        raw_entry = zlib.decompress(spacked)
        if len(raw_entry) != rlen:
            sys.exit(f"Corrupt sensor archive entry {sname}")
        sensor_names.add(sname)
        nb = sname.encode() + b"\0"
        body += (
            struct.pack("<IIQQ", len(nb), smode, len(raw_entry), len(spacked))
            + addon.pad8(nb)
            + addon.pad8(spacked)
        )
        count += 1
    required_sensor_files = {
        "sensors/vendor/etc/sensors/sns_reg_config",
        "sensors/sys/devices/soc0/soc_id",
    }
    if not required_sensor_files.issubset(sensor_names):
        sys.exit(f"Sensor archive missing required inputs: {required_sensor_files - sensor_names}")
(out / "service.bin").write_bytes(
    struct.pack("<8sIIQ", magic, count, flags, len(body) + 24) + body
)
