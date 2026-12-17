from pathlib import Path
import json, subprocess, sys, hashlib

root = Path(__file__).resolve().parents[1]
base = root.parent / "nt01-ipados18"
out = root / "out" / (sys.argv[1] if len(sys.argv) > 1 else "22G100")
ref = base / "build/fileset-reference/mach.release.bcm2837.unstripped.noctf"
d = json.loads((base / "hw/build/kernel.json").read_text())
assert hashlib.sha256(ref.read_bytes()).hexdigest() == d["reference_sha256"]
cmd = [
    sys.executable,
    base / "scripts/emit_prelink_11417.py",
    "--kernel",
    out / "mach.development.bcm2837.unstripped.noctf",
    "--prelinked",
    d["kernelcache"],
    "--slide",
    d["collection_slide"],
    "--fileset-reference",
    ref,
    "--output",
    out / "kernel.macho",
]
for name in d["closure"]:
    cmd += ["--root", name]
for name, addr in d["early_security_init"].items():
    cmd += ["--early-security-init", name + "=" + addr]
if d["allow_missing"]:
    cmd.append("--allow-missing")
subprocess.run(cmd, check=True)
r = json.loads((out / "kernel.json").read_text())
for k in ["missing", "stubbed", "closure", "early_security_init"]:
    if r[k] != d[k]:
        raise SystemExit(f"Baseline mismatch in {k}")
layout = r.get("statistics", {}).get("segment_layout", {})
for seg in ("__TEXT", "__DATA_CONST", "__TEXT_EXEC", "__QCOM_EXEC", "__DATA"):
    if seg in layout and int(layout[seg]["size"], 0):
        print(f"prelink {seg}: {layout[seg]['new']} size={layout[seg]['size']}")
