"""Resolve tested audio hardware combinations independently of iOS."""
from pathlib import Path
import json
import re

ROOT = Path(__file__).resolve().parents[1]


def audio_models(root=ROOT):
    return sorted(p.stem for p in (root / "models").glob("*.json")
                  if "audio" in json.loads(p.read_text()))


class AudioModel:
    # Each entry selects an implemented electrical path, never a product name.
    routes = {("sm8650", "aw882xx", "wcd939x"): "Aw882xx.c"}

    def __init__(self, name, root=ROOT):
        if not re.fullmatch("[a-z0-9_]+", name) or name not in audio_models(root):
            raise ValueError(f"No audio configuration for {name}")
        config = json.loads((root / "models" / f"{name}.json").read_text())["audio"]
        key = tuple(config.get(k) for k in ("soc", "amplifier", "codec"))
        if key not in self.routes:
            raise ValueError(f"Unsupported audio route {key}")
        soc, amplifier, _ = key
        self.platform = Path("platform") / soc / "audio"
        self.amplifier = Path("chips") / amplifier / self.routes[key]
        self.flags = []
        for role in ("adsp", "audio"):
            header = f"{name}_{role}.h"
            if not (root / "models" / header).is_file():
                raise ValueError(f"Missing board resources {header}")
            self.flags.append(f'-DQP_{role.upper()}_MODEL="{header}"')
