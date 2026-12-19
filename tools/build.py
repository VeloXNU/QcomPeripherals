"""Compile isolated objects using the device project's own XNU build records."""

from pathlib import Path
import json, os, sys, subprocess

root = Path(__file__).resolve().parents[1]
import xnu as hw
import argparse
import uuid
from radio_model import RadioModel, models

parser = argparse.ArgumentParser()
parser.add_argument("--ios", choices=("18", "27"), required=True)
parser.add_argument("--service", action="store_true")
parser.add_argument("--bt-product", action="store_true", help="J720 Bluetooth product metadata on 22G100")
parser.add_argument("--trace-bt-properties", action="store_true")
parser.add_argument("--trace-bt-exit", action="store_true",
                    help="22G100 only: sample the first two Bluetooth service exits and initial HCI statuses")
selection = parser.add_mutually_exclusive_group()
selection.add_argument("--audio-only", action="store_true", help="22G100 kernel without wireless backends")
selection.add_argument("--wifi-only", action="store_true")
selection.add_argument("--bluetooth-only", action="store_true")
parser.add_argument("--module-only", action="store_true")
parser.add_argument("--audio", action="store_true", help="link audio and managed ADSP into a separate 22G100 kernel")
parser.add_argument("--peripherals", action="store_true", help="link thermal, battery, sensors, and registry into the 22G100 kernel")
parser.add_argument(
    "--model",
    choices=models(),
    default="qvanise",
)
parser.add_argument("--wifi", help="Assert the selected model uses this chip")
parser.add_argument("--test-ble-service", type=uuid.UUID,
                    help="Count complete reports for one synthetic GATT service in a test kernel")
parser.add_argument("--build", choices=("24B156","24A446","22G100"))
args = parser.parse_args()
if args.audio_only:
    if args.service or args.bt_product or args.trace_bt_exit or args.trace_bt_properties or args.test_ble_service:
        parser.error("Radio services and diagnostics require a wireless backend")
    args.audio = True
if args.test_ble_service and (args.ios != "18" or args.module_only or args.wifi_only or not args.service):
    parser.error("Service matching requires a temporary iOS 18 Bluetooth service kernel")
if (args.trace_bt_exit or args.trace_bt_properties or args.bt_product) and (args.ios != "18" or args.module_only or args.wifi_only):
    parser.error("Bluetooth exit tracing requires the 18 Bluetooth kernel")
model = RadioModel(args.model)
if args.wifi and args.wifi != model.chips["wifi"]:
    parser.error("Wi-Fi chip does not match model")
model_flags = model.flags()
legacy = args.ios == "18"
build, objdir, xnu = hw.target(args.ios, args.build)
out = root / "out" / build
if args.audio:
    if not legacy or args.module_only:
        parser.error("Use tools/build-audio.py for standalone 18/27 audio objects")
    subprocess.run([sys.executable, root / "tools/build-audio.py", "--ios", args.ios,
                    "--model", args.model], check=True)
    audio_object = out / "audio" / args.model / "Audio.o"
    out = out.with_name("22G100-audio" if args.audio_only else "22G100-with-audio")
if args.peripherals:
    if not legacy or args.module_only:
        parser.error("Use tools/build-peripherals.py for standalone 18/27 peripheral objects")
    base_out = root / "out" / ("22G100" if legacy else "24A446")
    subprocess.run([sys.executable, root / "tools/build-peripherals.py", "--ios", args.ios,
                    "--model", args.model], check=True)
    peripherals_object = base_out / "peripherals" / args.model / "Peripherals.o"
out.mkdir(parents=True, exist_ok=True)
records = {
    cpp: hw.load_cmd_json(objdir / p)
    for cpp, p in [
        (True, "iokit/DEVELOPMENT/IOPlatformExpert.cpo.json"),
        (False, "bsd/DEVELOPMENT/kern_exec.o.json"),
    ]
}
inc = [
    "-I" + str(root / p)
    for p in [
        "include",
        "chips",
        "wireless/wifi",
        "wireless/bluetooth",
        "core/mhi",
        "platform/qcom",
        "adapters/kernel",
        "models",
        "platform/sm8550",
        "iokit/apple80211",
        "iokit/xnu",
        "drivers/Ath12kWifi/include",
        "drivers/QcaBluetooth/include",
    ]
]
inc += ["-I" + str(p) for p in [xnu / "osfmk"]]
if legacy:
    inc.extend(["-DQW_BEST_EFFORT_ERROR_REPORTING=1", "-DQW_HOST_MODEL_VSC=1"])
if args.trace_bt_exit:
    inc.append("-DQBT_TRACE_STARTUP=1")
bt = root / "drivers/QcaBluetooth"
soc = root / "platform/sm8550"
inc += ["-I" + str(p) for p in [bt / "src", bt / "shim", bt / "out/linux"]]
sources = ["platform/qcom/ComboPower.cpp", soc / "Sm8550Gcc.c"]
if not args.bluetooth_only and not args.audio_only:
    sources += [
        "core/mhi/MhiBoot.c",
        "iokit/xnu/WifiFirmware.c",
        "platform/qcom/WifiProbe.cpp",
        "iokit/apple80211/WifiNet.cpp",
    ]
elif args.service:
    parser.error("The supplicant requires Wi-Fi")
if args.audio_only:
    sources = [soc / "Sm8550Gcc.c"]
elif not args.wifi_only:
    sources += [
        "iokit/xnu/BluetoothFirmware.c",
        "platform/qcom/BluetoothProbe.cpp",
        bt / "out/linux/btqca.c",
        soc / "Sm8550GeniUart.c",
        soc / "Sm8550QupDma.c",
    ]
    sources += [
        bt / "src" / ("qbt_" + x + ".c") for x in ("core", "linux", "geni", "transport")
    ]
if legacy and not args.module_only:
    sources.append("adapters/xnu-11417/legacy_abi_22g100.c")
errors = []
objects = []
for f in sources:
    src = root / f
    obj = out / (src.stem + ".o")
    if build == "24B156" and src.name == "WifiNet.cpp":
        # IOUserClient in this SDK references the existing board authorization
        # callback. Preserve its service identity, caller hash and entitlement.
        import hashlib
        policy = xnu.parent / "worktree/src/kernel/wifi/Nt01WifiApi.inc"
        raw = policy.read_bytes()
        if hashlib.sha256(raw).hexdigest() != "9108770521ca362f304464e282c78d332e738b3c6fa8555766a9df2289b67bc4":
            raise ValueError("review 24B156 Wi-Fi authorization callback")
        text = raw.decode()
        gate = text[text.index('extern "C" bool nt01WifiApiMayOpenService'):]
        gate = gate.replace("nt01WifiApiInterface", "wifiApiInterface")
        gate = gate.replace("nt01WifiClientEntitled", "wifiClientEntitled")
        local = out / src.name
        local.write_text(src.read_text() + "\n" + gate)
        src = local
    cmd = hw.build_compile_cmd(
        records[src.suffix == ".cpp"],
        src,
        obj,
        inc,
        model_flags,
    )
    if args.test_ble_service and src.name == "qbt_core.c":
        wire = ",".join(str(b) for b in reversed(args.test_ble_service.bytes))
        cmd.extend(["-I" + str(root / "tests/stress"), "-DQBT_TEST_SERVICE=" + wire])
    cmd.append("-DQW_ASSOC_EVENT_PAYLOAD=" + ("0" if legacy else "1"))
    cmd.extend(["-Wno-sign-compare", "-Oz"])
    objects.append(obj)
    obj.unlink(missing_ok=True)
    r = subprocess.run(
        cmd,
        cwd=records[src.suffix == ".cpp"]["directory"],
        env=dict(os.environ, SDKROOT=hw.SDKROOT_IOS),
        capture_output=True,
        text=True,
    )
    obj.with_suffix(".log").write_text(r.stdout + r.stderr)
    print(src.name, r.returncode, flush=True)
    if r.returncode:
        print(*[s for s in r.stderr.splitlines() if "error:" in s][:6], sep="\n")
        errors.append(f)
if errors:
    sys.exit(1)
import shlex

if not args.bluetooth_only and not args.audio_only:
    net = out / "WifiNet.o"
    subprocess.run(
        [
            "/opt/homebrew/opt/llvm/bin/llvm-objcopy",
            "--remove-section=__DATA,__mod_init_func",
            "--globalize-symbol=__GLOBAL__sub_I_WifiNet.cpp",
            net,
        ],
        check=True,
    )
ath = [] if args.bluetooth_only or args.audio_only else [out.parent / ("ath" + args.ios) / "station.o"]
if any(not o.is_file() for o in ath):
    sys.exit("Build station first")
if not legacy or args.module_only:
    name = (
        "Bluetooth"
        if args.bluetooth_only
        else ("Wifi" if args.wifi_only else "QcomPeripherals")
    )
    subprocess.run(
        [
            "xcrun",
            "ld",
            "-r",
            "-arch",
            "arm64e",
            *objects,
            *ath,
            "-o",
            out / (name + ".o"),
        ],
        check=True,
    )
    # ld -r permits unresolved XNU imports. Our own backend entry points
    # must already be present after LLVM internalization.
    imports = subprocess.check_output(
        ["xcrun", "nm", "-u", "-j", out / (name + ".o")], text=True
    ).splitlines()
    missing = sorted(sym for sym in imports if sym.startswith(("_nw_wifi_", "_qbt_")))
    if missing:
        sys.exit("Missing wireless backend exports: " + ", ".join(missing))
    sys.exit(0)
flags = shlex.split((hw.OBJ_DIR / ".LDFLAGS").read_text().strip("\0\n "))
fl = out / "link.filelist"
files = (hw.RELINK / "relink.filelist").read_text().rstrip()
def replace_kernel_object(files, rec, local, extra_inc=(), extra_flags=()):
    source = Path(rec["file"])
    obj = local.with_suffix(".cpo" if local.suffix == ".cpp" else ".o")
    cmd = hw.build_compile_cmd(rec, local, obj, ["-I" + str(source.parent), *extra_inc], list(extra_flags))
    subprocess.run(
        cmd,
        cwd=rec["directory"],
        env=dict(os.environ, SDKROOT=hw.SDKROOT_IOS),
        check=True,
        stderr=(local.with_suffix(".log")).open("w"),
    )
    old = str(Path(rec["directory"]) / obj.name)
    assert files.count(old) == 1
    return files.replace(old, str(obj))


if args.trace_bt_properties or args.bt_product:
    import hashlib
    rec = hw.load_cmd_json(hw.OBJ_DIR / "iokit/DEVELOPMENT/IOUserClient.cpo.json")
    source = Path(rec["file"]).read_bytes()
    if hashlib.sha256(source).hexdigest() != "fb7a71acdcd38badb5453c78b48d01c6574bca7cc396909f4cc600e578ed7757":
        sys.exit("Expected Mac 22G100 IOUserClient.cpp")
    start = source.index(b"static OSObject *\nIOCopyPropertyCompatible(")
    end = source.index(b"/* Routine io_registry_entry_get_property */", start)
    original = source[start:end]
    assert original.count(b"return obj;") == 2
    extra = root / "adapters/xnu-11417"
    additions = b""
    if args.bt_product:
        if model.manifest("bluetooth").get("lowEnergy") is True:
            additions += b"#define QW_PRODUCT_LE 1\n"
        additions += (extra / "bt-product.inc").read_bytes()
        last = original.rindex(b"return obj;")
        original = original[:last] + b"if (!obj) obj = qw_bluetooth_product(regEntry, name);\n\t" + original[last:]
    if args.trace_bt_properties:
        additions += (extra / "bt-properties.inc").read_bytes()
        original = original.replace(b"return obj;", b"qw_trace_radio_property(regEntry, name, obj != nullptr); return obj;")
    local = out / "IOUserClient.cpp"
    local.write_bytes(source[:start] + additions + original + source[end:])
    files = replace_kernel_object(files, rec, local)

if args.trace_bt_exit:
    import hashlib
    rec = hw.load_cmd_json(hw.OBJ_DIR / "bsd/DEVELOPMENT/kern_exit.o.json")
    source = Path(rec["file"]).read_bytes()
    if hashlib.sha256(source).hexdigest() != "a0d47eac749cb5eeac31506e0ec3affaea69bd9f039882eb9d44b45480ad8cbb":
        sys.exit("Expected Mac 22G100 kern_exit.c")
    marker = b"bool watched_proc ="
    if source.count(marker) != 1:
        sys.exit("Unexpected fatal exit diagnostic")
    trace = (root / "adapters/xnu-11417/bt-exit.inc").read_bytes()
    local = out / "kern_exit.c"
    local.write_bytes(source.replace(marker, trace + marker))
    files = replace_kernel_object(files, rec, local)

if args.service:
    import hashlib

    rec = records[False]
    source = Path(rec["file"])
    if (
        hashlib.sha256(source.read_bytes()).hexdigest()
        != "95201962c129937685ec850d3df284ab2a990a99bf14150ff60533a502a3c9aa"
    ):
        sys.exit("Expected Mac 22G100 kern_exec.c")
    marker = "static const char daemons_source[]"
    fn_marker = "static int\nload_init_program_at_path("
    snap_marker = '\tboot_progress_stage("boot snapshot enter");'
    original = source.read_text()
    assert original.count(marker) == 1
    assert original.count(fn_marker) == 1
    assert original.count(snap_marker) == 1
    local = out / "kern_exec.c"
    patched = (
        original.replace(
            marker,
            (root / "adapters/xnu-11417/services.inc").read_text() + marker,
        )
        .replace(
            fn_marker,
            (root / "adapters/xnu-11417/audio-prefs.inc").read_text() + fn_marker,
        )
        .replace(
            snap_marker,
            "\tqp_boot_audio_prefs(p, (user_addr_t)scratch_addr);\n" + snap_marker,
        )
    )
    local.write_text(patched)
    files = replace_kernel_object(files, rec, local)
if args.audio:
    objects.append(audio_object)
if args.peripherals:
    objects.append(peripherals_object)

# Compressed boot-args (zba1:/zba0:) support in standard __TEXT_EXEC (not __QCOM_EXEC).
import hashlib as _hashlib
codec_rec = hw.load_cmd_json(hw.OBJ_DIR / "pexpert/DEVELOPMENT/pe_bootargs.o.json")
codec_src = root / "adapters/xnu-11417/BootArgsCodec.c"
codec_obj = out / "BootArgsCodec.o"
codec_cmd = hw.build_compile_cmd(
    codec_rec,
    codec_src,
    codec_obj,
    ["-I" + str(root / "adapters/xnu-11417")],
    ["-DNT01_XNU_KERNEL=1"],
)
codec_obj.unlink(missing_ok=True)
subprocess.run(
    codec_cmd,
    cwd=codec_rec["directory"],
    env=dict(os.environ, SDKROOT=hw.SDKROOT_IOS),
    check=True,
    stderr=(codec_obj.with_suffix(".log")).open("w"),
)

ba_source = Path(codec_rec["file"]).read_bytes()
if _hashlib.sha256(ba_source).hexdigest() != "2631e83be9a7b655ecc7bcaffc2912bc0388eb30925fedee98991546a8bb92d7":
    sys.exit("Expected Mac 22G100 pe_bootargs.c")
ba_marker = (
    b"char *\nPE_boot_args(\n\tvoid)\n{\n"
    b"\treturn (char *)((boot_args *)PE_state.bootArgs)->CommandLine;\n}"
)
if ba_source.count(ba_marker) != 1:
    sys.exit("Unexpected PE_boot_args implementation")
ba_local = out / "pe_bootargs.c"
ba_local.write_bytes(
    ba_source.replace(ba_marker, b'#define NT01_XNU_KERNEL 1\n#include "pe-bootargs.inc"')
)
files = replace_kernel_object(
    files,
    codec_rec,
    ba_local,
    extra_inc=["-I" + str(root / "adapters/xnu-11417")],
    extra_flags=["-DNT01_XNU_KERNEL=1"],
)

sysctl_rec = hw.load_cmd_json(hw.OBJ_DIR / "bsd/DEVELOPMENT/kern_sysctl.o.json")
sysctl_source = Path(sysctl_rec["file"]).read_bytes()
if _hashlib.sha256(sysctl_source).hexdigest() != "1722efbf946766bc077f9f7366cd363e1e8e2f823180dfe23f0f486a1d66367b":
    sys.exit("Expected Mac 22G100 kern_sysctl.c")
sysctl_marker = (
    b"\tint error;\n\tchar buf[BOOT_LINE_LENGTH];\n\n"
    b"\tstrlcpy(buf, PE_boot_args(), BOOT_LINE_LENGTH);\n"
    b"\terror = sysctl_io_string(req, buf, BOOT_LINE_LENGTH, 0, NULL);\n"
    b"\treturn error;"
)
if sysctl_source.count(sysctl_marker) != 1:
    sys.exit("Unexpected sysctl_sysctl_bootargs implementation")
sysctl_local = out / "kern_sysctl.c"
sysctl_local.write_bytes(
    sysctl_source.replace(sysctl_marker, b"\treturn sysctl_io_string(req, PE_boot_args(), 0, 1, NULL);")
)
files = replace_kernel_object(files, sysctl_rec, sysctl_local)

# Place all QcomPeripherals executable text into __QCOM_EXEC (mapped inside the
# 22G100 KC __TEXT_EXEC collection ROX range) so wireless + audio + future modules merge cleanly.
qcom_combined = out / "QcomPeripherals.combined.o"
qcom_exec = out / "QcomPeripherals.exec.o"
subprocess.run(
    ["xcrun", "ld", "-r", "-arch", "arm64e", *(objects + ath), "-o", qcom_combined],
    check=True,
)
imports = subprocess.check_output(["xcrun", "nm", "-u", "-j", qcom_combined], text=True).splitlines()
prefixes = []
if not args.bluetooth_only and not args.audio_only:
    prefixes.append("_nw_wifi_")
if not args.wifi_only and not args.audio_only:
    prefixes.append("_qbt_")
if prefixes:
    missing = sorted(sym for sym in imports if sym.startswith(tuple(prefixes)))
    if missing:
        sys.exit("Missing wireless backend exports: " + ", ".join(missing))
subprocess.run(
    [
        "xcrun",
        "ld",
        "-r",
        "-arch",
        "arm64e",
        "-rename_section",
        "__TEXT",
        "__text",
        "__QCOM_EXEC",
        "__text",
        qcom_combined,
        "-o",
        qcom_exec,
    ],
    check=True,
)
flags = [
    f.replace("__TEXT_EXEC:", "__TEXT_EXEC:__QCOM_EXEC:")
    if f.startswith("-Wl,-segment_order,")
    else f
    for f in flags
]
fl.write_text(files + "\n" + "".join(str(o) + "\n" for o in (qcom_exec, codec_obj)))
libs = json.loads((root / "adapters/xnu-11417/libs.json").read_text())
target = out / "mach.development.bcm2837.unstripped.noctf"
cmd = (
    flags[:-1]
    + [
        "-filelist",
        fl,
        "lastkerneldataconst.o",
        "lastkernelconstructor.o",
        "nonlto.o",
        "version.o",
        "-o",
        target,
        flags[-1],
        f"-L{hw.ROOT}/.cache/fakeroot/usr/local/lib/kernel",
        "-lfirehose_kernel",
        "-Wl,-segprot,__QCOM_EXEC,r-x,r-x",
        "-Wl,-sectalign,__QCOM_EXEC,__text,0x1000",
        hw.ROOT / "build/corecrypto-2023/libcorecrypto_kernel_noasm-namespaced.a",
        f"-Wl,-force_load,{hw.ROOT}/build/libpthread-kernel/libpthread_kernel.a",
    ]
    + [f"-Wl,-force_load,{hw.DRV_BUILD}/{n}.a" for n in libs]
)
with (out / "link.log").open("w") as log:
    rc = subprocess.call(cmd, cwd=hw.OBJ_DIR, stdout=log, stderr=subprocess.STDOUT)
if rc:
    print((out / "link.log").read_text()[-1300:])
sys.exit(rc)
