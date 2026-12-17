"""Build the universal peripherals module (Thermal, Battery, Sensors, Registry) independently of iOS."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import xnu
from peripheral_model import PeripheralModel, peripheral_models

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--ios", required=True, choices=("18", "27"))
parser.add_argument("--model", required=True, choices=peripheral_models())
args = parser.parse_args()

model = PeripheralModel(args.model)
legacy = args.ios == "18"
out = root / "out" / ("22G100" if legacy else "24A446") / "peripherals" / args.model
out.mkdir(parents=True, exist_ok=True)
objdir = xnu.OBJ_DIR if legacy else xnu.KIMI_TREE / "build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837"
tree = xnu.XNU_SRC if legacy else xnu.KIMI_TREE / ".cache/xnu-work"

inc_dirs = [
    "include",
    "platform/qcom",
    "platform/qcom/thermal",
    "platform/qcom/power",
    "platform/qcom/adsp",
    "platform/qcom/sensors",
    "platform/sm8550",
    "audio/kernel",
    "thermal",
    "power",
    "sensors",
    "haptics",
    "models",
]
inc = ["-I" + str(root / p) for p in inc_dirs] + ["-I" + str(tree / "osfmk")]
extra_flags = model.flags()

sources = [
    "platform/qcom/PeripheralRegistryRuntime.cpp",
    "platform/qcom/thermal/ThermalProbe.cpp",
    "platform/qcom/power/QcomBattmgr.c",
    "power/kernel/QcomBatteryService.cpp",
    "platform/qcom/power/BatteryProbe.cpp",
    "platform/qcom/adsp/QcomQrtr.c",
    "platform/qcom/adsp/QcomQrtrBridge.c",
    "platform/qcom/sensors/QcomSscClient.c",
    "platform/qcom/sensors/QcomSensorRpc.cpp",
    "platform/qcom/sensors/QcomSensorProbe.cpp",
]

objects = []
for rel in sources:
    src = root / rel
    obj = out / (src.stem + ".o")
    record = xnu.load_cmd_json(
        objdir / ("iokit/DEVELOPMENT/IOPlatformExpert.cpo.json"
                  if src.suffix == ".cpp" else "bsd/DEVELOPMENT/kern_exec.o.json")
    )
    cmd = xnu.build_compile_cmd(record, src, obj, inc, extra_flags)
    obj.unlink(missing_ok=True)
    r = subprocess.run(
        cmd,
        cwd=record["directory"],
        env=dict(os.environ, SDKROOT=xnu.SDKROOT_IOS),
        capture_output=True,
        text=True,
    )
    obj.with_suffix(".log").write_text(r.stdout + r.stderr)
    print(src.name, r.returncode, flush=True)
    if r.returncode:
        print(*[s for s in (r.stderr + r.stdout).splitlines() if "error:" in s][:10], sep="\n")
        sys.exit(r.returncode)
    if src.stem == "QcomBatteryService":
        subprocess.run(
            [
                "/opt/homebrew/opt/llvm/bin/llvm-objcopy",
                "--remove-section=__DATA,__mod_init_func",
                "--globalize-symbol=__GLOBAL__sub_I_QcomBatteryService.cpp",
                obj,
            ],
            check=True,
        )
    objects.append(obj)

module = out / "Peripherals.o"
subprocess.run(["xcrun", "ld", "-r", "-arch", "arm64e", *objects, "-o", module], check=True)
imports = subprocess.check_output(["xcrun", "nm", "-u", module], text=True)
(out / "imports.txt").write_text(imports)
if "__GLOBAL__sub_I_QcomBatteryService.cpp" in imports:
    raise SystemExit("Missing battery service initializer")
print(module, flush=True)
