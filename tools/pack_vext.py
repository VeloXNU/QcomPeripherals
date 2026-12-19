#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Build QcomAudio-<ver>.vext, QcomWireless-<ver>.vext, and QcomSensors-<ver>.vext."""
from __future__ import annotations

import argparse
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

WORKSPACE = Path(os.environ.get("VELO_WORKSPACE", Path(__file__).resolve().parents[2]))
DEFAULT_VEXT_PACK = WORKSPACE / "VeloLoop/tools/vext_pack.py"
DEFAULT_GPUADDON = WORKSPACE / "nt01-ipados18/build/veloboot-dsu18/velo3-work/new.gpuaddon.pre-sapd"
DEFAULT_OUT = WORKSPACE / "nt01-ipados18/build/veloboot-dsu18/vext-out"


def parse_ngpuadd2(gpuaddon: Path) -> list[tuple[str, int, bytes]]:
    b = gpuaddon.read_bytes()
    magic, cnt, _, total = struct.unpack_from("<8sIIQ", b, 0)
    if magic != b"NGPUADD2" or total != len(b):
        raise ValueError("invalid NGPUADD2 header")
    out = []
    at = 24
    for _ in range(cnt):
        plen, mode, rsz, csz = struct.unpack_from("<IIQQ", b, at)
        at += 24
        name = b[at : at + plen - 1].decode("utf-8")
        at += (plen + 7) & ~7
        raw = zlib.decompress(b[at : at + csz])
        if len(raw) != rsz:
            raise ValueError(f"size mismatch: {name}")
        at += (csz + 7) & ~7
        out.append((name, mode, raw))
    return out


def run_pack(vext_pack: Path, src_dir: Path, out_dir: Path) -> None:
    subprocess.run([sys.executable, str(vext_pack), "build", str(src_dir), "-o", str(out_dir)], check=True)


def build_audio(vext_pack: Path, entries: list[tuple[str, int, bytes]], out_dir: Path, ver: str, min_ios: str) -> None:
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        cnt = 0
        for name, mode, data in entries:
            if not name.startswith("audio/"):
                continue
            dst = root / "hal" / name[len("audio/") :]
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(data)
            dst.chmod(mode)
            cnt += 1
        if cnt == 0:
            raise RuntimeError("no audio/* entries found")
        (root / "manifest.ini").write_text(
            f"""[meta]
name = QcomAudio
version = {ver}
priority = 30
min_ios = {min_ios}
max_ios = *
devices = *

[mount]
src = hal
dst = /System/Library/Audio/Plug-Ins/HAL
probe_lower = /System/Library/Audio/Plug-Ins/HAL/BuiltinAudioPlugin.driver
probe_upper = /System/Library/Audio/Plug-Ins/HAL/QcomAudio.driver/Info.plist
""",
            encoding="utf-8",
        )
        run_pack(vext_pack, root, out_dir)


def build_wireless(vext_pack: Path, entries: list[tuple[str, int, bytes]], out_dir: Path, ver: str, min_ios: str) -> None:
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        cnt = 0
        for name, mode, data in entries:
            if name.startswith("nt01-wifi/bin/"):
                dst = root / "bin" / name[len("nt01-wifi/bin/") :]
            elif name.startswith("firmware/"):
                dst = root / name
            else:
                continue
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(data)
            dst.chmod(mode)
            cnt += 1
        if cnt == 0:
            raise RuntimeError("no wireless/firmware entries found")
        (root / "manifest.ini").write_text(
            f"""[meta]
name = QcomWireless
version = {ver}
priority = 35
min_ios = {min_ios}
max_ios = *
devices = qvanise

[mount]
src = bin
dst = /usr/libexec
probe_lower = /usr/libexec/launchd_cache_loader
probe_upper = /usr/libexec/unixnu-wpa_supplicant
""",
            encoding="utf-8",
        )
        run_pack(vext_pack, root, out_dir)


def build_sensors(vext_pack: Path, entries: list[tuple[str, int, bytes]], out_dir: Path, ver: str, min_ios: str) -> None:
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        cnt = 0
        for name, mode, data in entries:
            if not name.startswith("sensors/"):
                continue
            dst = root / name
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(data)
            dst.chmod(mode)
            cnt += 1
        if cnt == 0:
            raise RuntimeError("no sensors/* entries found")
        (root / "manifest.ini").write_text(
            f"""[meta]
name = QcomSensors
version = {ver}
priority = 45
min_ios = {min_ios}
max_ios = *
devices = qvanise
""",
            encoding="utf-8",
        )
        run_pack(vext_pack, root, out_dir)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pkg", choices=("all", "audio", "wireless", "sensors"), default="all")
    ap.add_argument("--from-gpuaddon", type=Path, default=DEFAULT_GPUADDON)
    ap.add_argument("--vext-pack", type=Path, default=DEFAULT_VEXT_PACK)
    ap.add_argument("--version", default="1.0.0")
    ap.add_argument("--min-ios", default="18.0")
    ap.add_argument("-o", "--out", type=Path, default=DEFAULT_OUT)
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)

    entries = parse_ngpuadd2(args.from_gpuaddon)
    if args.pkg in ("all", "audio"):
        build_audio(args.vext_pack, entries, args.out, args.version, args.min_ios)
    if args.pkg in ("all", "wireless"):
        build_wireless(args.vext_pack, entries, args.out, args.version, args.min_ios)
    if args.pkg in ("all", "sensors"):
        build_sensors(args.vext_pack, entries, args.out, args.version, args.min_ios)


if __name__ == "__main__":
    main()
