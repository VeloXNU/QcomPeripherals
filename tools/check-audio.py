"""Validate only the selected boot diagnostic. Never infer App audio."""
import argparse
import json
from pathlib import Path
import re

def check(evidence, log, amps, full=False, require_io=False):
    for key in ("panic", "a_panic", "meta_panic"):
        if evidence.get(key) is not False:
            raise ValueError(f"Unconfirmed boot health: {key}")
    if not evidence.get("markers", {}).get("A.gpu_hfi_table"):
        raise ValueError("Missing GPU HFI")
    if not re.search(r"NT01_GMU_GATE .*adsp=13\b", log):
        raise ValueError("ADSP startup incomplete")
    if full:
        hal = re.search(r"QP_AUDIO_HAL=(\d+)/(-?\d+)\b", log)
        if not hal or hal[2] != "0":
            raise ValueError(f"Audio HAL mount failed: {hal.group(0) if hal else 'missing'}")
        ready = re.search(
            r"QP_AUDIO ready st=(\d+) status=(\d+) amps=([0-9a-f]+) lock=([0-9a-f]+) err=([0-9a-f]+) smmu=([0-9a-f]+) bus=([0-9a-f]+) svc=(-?\d+) mic=(-?\d+) cap=(-?\d+) ms=(\d+)",
            log,
        )
        if (
            not ready
            or ready[1] != "60"
            or ready[2] not in ("0", "1")
            or ready[3] != "f"
            or ready[5] != "0"
            or ready[8] != "1"
            or ready[9] != "9"
            or ready[10] != "7"
        ):
            raise ValueError(f"Audio framework not ready: {ready.group(0) if ready else 'missing'}")
        if not re.search(r"QP_AUDIO_SVC st=1\b", log):
            raise ValueError("Missing QcomAudio IOKit service publish")
        mic = re.search(r"QP_MIC dev=(\d+) efuse=0x([0-9a-f]+) id=0x([0-9a-f]+)", log)
        if not mic:
            raise ValueError("Missing WCD939x SoundWire microphone enumeration")
        opens = [int(x) for x in re.findall(r"QP_AUDIO_UC open=(\d+)", log)]
        if not opens or max(opens) < 1:
            raise ValueError("Audio daemon never opened QcomAudioUserClient")
        out_starts = len(re.findall(r"QP_AUDIO_OUT start\b", log))
        in_starts = re.findall(r"QP_AUDIO_IN start ok=(\d+)", log)
        diags = re.findall(
            r"QP_AUDIO_DIAG tag=(\S+) .*? peak=0x([0-9a-f]+) out_f=(\d+) in_f=(\d+) .*? mix=(\d+)",
            log,
        )
        locked_amps = sorted(
            {
                int(idx)
                for idx, st in re.findall(r"QP_AW_(?:UP|ST)\[(\d+)\][^\n]*?\bst=([0-9a-f]{4})\b", log)
                if (int(st, 16) & 0x0011) == 0x0011
            }
        )
        if require_io:
            if out_starts < 1:
                raise ValueError("No speaker playback started (QP_AUDIO_OUT start)")
            if in_starts.count("1") < 1:
                raise ValueError("No microphone capture started (QP_AUDIO_IN start ok=1)")
            if locked_amps != [0, 1, 2, 3]:
                raise ValueError(f"Speakers did not lock PLL on all 4 amps: {locked_amps}")
            if not any(
                int(out_f) > 0 and int(in_f) > 0 and (int(mix) > 0 or int(peak, 16) > 0)
                for _, peak, out_f, in_f, mix in diags
            ):
                raise ValueError(f"Missing active output+input frames/signal in QP_AUDIO_DIAG: {diags}")
        return (
            f"full audio ready (HAL={hal[1]}/{hal[2]} amps=f locked={locked_amps} mic=dev{mic[1]}/0x{mic[3]} "
            f"uc_opens={max(opens)} out_starts={out_starts} in_starts={in_starts} diags={diags})"
        )
    if not re.search(r"QP_AUDIO stage=52 status=1\b", log):
        raise ValueError("Audio framework not ready")
    if "QP_AUDIO_IN start" in log or "QP_AUDIO_UC open" in log:
        raise ValueError("Unexpected audio IO")
    if not amps:
        if not re.search(r"QP_AUDIO GPR ready status=1 answers=[1-9]\d*", log):
            raise ValueError("Missing GPR response")
        return "GPR ready"
    header = Path(__file__).resolve().parents[1] / "chips/aw882xx/Aw882xx.h"
    known = {int(value, 16): name for name, value in re.findall(
        r"#define AW_CHIP_ID_(\d+) 0x([0-9a-fA-F]+)u", header.read_text())}
    found = {}
    for addr, ok, value in re.findall(r"QP_AUDIO amp addr=(\w+) read=(\d+) id=(\w+)", log):
        chip = known.get(int(value, 16))
        if ok != "1" or not chip or found.setdefault(addr, chip) != chip:
            raise ValueError(f"Invalid amplifier response at {addr}: {value}")
    if set(found) != {"34", "35", "36", "37"}:
        raise ValueError(f"Incomplete amplifier set {found}")
    return f"GPR ready, amplifier IDs {found}"

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("artifact", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--amps", action="store_true")
    mode.add_argument("--full", action="store_true")
    parser.add_argument("--require-io", action="store_true", help="with --full, require active playback and capture IO")
    args = parser.parse_args()
    if args.require_io and not args.full:
        parser.error("--require-io requires --full")
    info = json.loads((args.artifact / "evidence.json").read_text())
    log = (args.artifact / "usb-kernel.log").read_text(errors="replace")
    print(info["run_tag"], check(info, log, args.amps, full=args.full, require_io=args.require_io))
