"""Append verified device data to an unchanged NGPUADD2 graphics payload."""

import argparse
from radio_payload import append_firmware
from pathlib import Path
from radio_model import RadioModel, models

root = Path(__file__).resolve().parents[1]
base = (
    root.parent
    / "nt01-ipados18/hw/wp-linear/quad-build/verified/payloads/kernel.macho.gpuaddon"
)
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--model", choices=models(), default="qvanise")
parser.add_argument("--source", type=Path)
parser.add_argument("--output", type=Path, default=root / "out/22G100/addon.bin")
args = parser.parse_args()
model = RadioModel(args.model)
manifest = model.manifest("wifi")
fw = args.source or root.parent / "nt01-kit/src/kernel/firmware" / model.chips["wifi"]
payload = append_firmware(base.read_bytes(), manifest, fw)
args.output.parent.mkdir(parents=True, exist_ok=True)
args.output.write_bytes(payload)
print(args.output, len(payload))
