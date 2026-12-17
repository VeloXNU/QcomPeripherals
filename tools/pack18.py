"""Create a new host-only test candidate, without scheduling or writing a device."""

import argparse, json, hashlib, subprocess, sys, tomllib
from radio_payload import append_firmware
from pathlib import Path
from service18_paths import service_paths
from radio_model import RadioModel, models

root = Path(__file__).resolve().parents[1]
base = root.parent / "nt01-ipados18"
reference = base / "hw/wp-linear/quad-build/verified"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("batch")
audio = parser.add_mutually_exclusive_group()
audio.add_argument("--amp-check", action="store_true", help="read amplifier IDs without PCM")
audio.add_argument("--gpr-check", action="store_true", help="managed DSP and GPR check without PCM")
audio.add_argument("--adsp-survey", action="store_true",
                    help="read-only DSP inventory using the unchanged reference userspace")
audio.add_argument("--audio-full", action="store_true",
                    help="enable full ADSP, speaker playback, mic capture and HAL plugin (adsp=3 audio=5)")
parser.add_argument("--model", choices=models(), default="qvanise")
parser.add_argument("--bluetooth", action="store_true",
                    help="Include pinned Bluetooth firmware and enable both controllers")
parser.add_argument("--bt-source", type=Path, default=root / "out/qca-cache")
variant = parser.add_mutually_exclusive_group()
variant.add_argument("--qca-bootstrap", action="store_true")
variant.add_argument("--standard-hci", action="store_true")
parser.add_argument("--load-test", action="store_true", help="include only in a temporary radio load test")
parser.add_argument("--compress-boot-args", action="store_true", help="encode boot-args with zba1:/zba0:")
parser.add_argument("--service-dir", type=Path, help="Use a separately staged service tree")
options = parser.parse_args()
has_audio_diag = options.amp_check or options.adsp_survey or options.gpr_check
standalone = has_audio_diag and not options.bluetooth
if options.audio_full and not options.bluetooth:
    parser.error("--audio-full currently requires --bluetooth --standard-hci combined service")
if standalone and (options.service_dir or options.load_test):
    parser.error("The standalone DSP inventory uses reference payloads only")
if options.adsp_survey and options.bluetooth:
    parser.error("--adsp-survey cannot combine with wireless")
if options.load_test and not options.standard_hci:
    parser.error("--load-test requires --standard-hci")
if (options.qca_bootstrap or options.standard_hci) and not options.bluetooth:
    parser.error("Bluetooth service variants require --bluetooth")
batch = (root / "out" / options.batch).resolve()
if batch.parent != (root / "out").resolve():
    sys.exit("Expected one output batch name")
target = batch / "verified"
if target.exists():
    sys.exit("Choose an unused batch")
original = json.loads((base / "hw/build/kernel.json").read_text())
report = json.loads((batch / "kernel.json").read_text())
for name in (
    "missing",
    "stubbed",
    "closure",
    "early_security_init",
    "reference_sha256",
):
    if report[name] != original[name]:
        sys.exit(f"Prelink mismatch in {name}")
kernel = batch / "kernel.macho"
image = kernel.read_bytes()
if hashlib.sha256(image).hexdigest() != report["candidate_sha256"]:
    sys.exit("Mismatched kernel report")
if has_audio_diag:
    if options.amp_check and b"QP_AUDIO amp addr=" not in image:
        sys.exit("Missing amplifier inventory code")
    if b"QP_AUDIO GPR ready" not in image or b"QP_ADSP inventory dtb=" not in image:
        sys.exit("Expected audio inventory code in kernel")
    if standalone and b"QW_SERVICE bin=" in image:
        sys.exit("Expected the standalone audio inventory kernel")
if not standalone and not all(
    token in image for token in (b"QW_SERVICE bin=", b"/private/var/ngpu/nt01-wifi/xpc",
                                 b"/usr/libexec/unixnu-wpa_supplicant")
):
    sys.exit("Missing iOS 18 service support. Rebuild the kernel with --service")
if options.audio_full:
    if not all(t in image for t in (b"QP_AUDIO_HAL=", b"QP_AUDIO ready st=", b"QP_MIC dev=")):
        sys.exit("Missing full audio / HAL mount code in kernel")
has_zba = b"QP_BOOTARGS_ZBA1" in image
del image
args = next(
    line
    for line in (reference / "unixnu.toml").read_text().splitlines()
    if line.startswith("args =")
)
params = tomllib.loads(args)["args"]
if not standalone:
    params += " nt01-wifi=1 -bt" if options.bluetooth else " nt01-wifi=1"
    tree, service = service_paths(root, options)
    payload = service / "service.bin"
    trust = service / "service.trustcache"
if options.audio_full:
    if any(t.startswith(("audio=", "adsp=")) for t in params.split()):
        sys.exit("Reference already contains audio parameters")
    payload_bytes = payload.read_bytes()
    if (b"audio/QcomAudio.driver/QcomAudio" not in payload_bytes or
            b"audio/QcomAudio.driver/_CodeSignature/CodeResources" not in payload_bytes):
        sys.exit("Service addon missing QcomAudio.driver HAL bundle (re-run package-service18.py --audio-hal)")
    params += " adsp=3 audio=5"
elif has_audio_diag:
    if any(t.startswith(("audio=", "adsp=")) for t in params.split()):
        sys.exit("Reference already contains audio parameters")
    if options.amp_check:
        params += " adsp=3 qp-aw=1"
    else:
        params += " adsp=3 qp-gpr=1" if options.gpr_check else " qp-scan=1"
    if standalone:
        payload = reference / "payloads/kernel.macho.gpuaddon"
        trust = reference / "payloads/kernel.macho.trustcache"
use_compress = options.compress_boot_args or len(params.encode("ascii")) >= 1024
if use_compress and not has_zba:
    sys.exit("Boot arguments >= 1024 bytes but kernel lacks QP_BOOTARGS_ZBA1")
if not use_compress and len(params.encode("ascii")) >= 1024:
    sys.exit("Boot arguments too long")
if options.bluetooth:
    manifest = RadioModel(options.model).manifest("bluetooth")
    combined = append_firmware(payload.read_bytes(), manifest, options.bt_source)
    payload = batch / "dual.bin"
    payload.write_bytes(combined)

cmd = [
    sys.executable,
    base / "scripts/pack_ipados18_v2.py",
    "--out",
    target,
    "--kernel",
    kernel,
    "--boot-args",
    params,
    "--trustcache",
    trust,
    "--gpuaddon",
    payload,
]
if use_compress:
    cmd.append("--compress-boot-args")
result = subprocess.run(
    cmd, cwd=base, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
)
(batch / "pack.log").write_text(result.stdout)
if (
    result.returncode
    or "WDT_BARK_MS=30000 WDT_BITE_MS=45000 (verify-guard-split PASS)"
    not in result.stdout
):
    sys.exit("Packaging or guard verification failed")
if options.service_dir:
    subprocess.run([sys.executable, root / "tests/test_service18.py", target / "payloads", tree], check=True)
print((target / "run-tag.txt").read_text().strip())
