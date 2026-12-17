"""Select both backends from a product model, independent of the OS target."""

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def models(root=ROOT):
    return sorted(p.stem for p in (root / "models").glob("*.json")
                  if p.with_suffix(".h").is_file())


class RadioModel:
    def __init__(self, name, root=ROOT):
        if name not in models(root):
            raise ValueError(f"Unknown radio model {name}")
        self.name = name
        self.root = root
        self.chips = json.loads((root / "models" / (name + ".json")).read_text())
        for role, headers in (("wifi", ("Identity.h", "Station.h")),
                              ("bluetooth", ("Controller.h",))):
            chip = self.chips.get(role, "")
            if not re.fullmatch("[a-z0-9_]+", chip):
                raise ValueError(f"Invalid {role} chip")
            folder = root / "chips" / chip
            for file in (*headers, f"firmware/{role}.json"):
                if not (folder / file).is_file():
                    raise ValueError(f"Missing {chip}/{file}")

    def manifest(self, role):
        path = self.root / "chips" / self.chips[role] / "firmware" / (role + ".json")
        manifest = json.loads(path.read_text())
        files = manifest["files"]
        if role == "bluetooth":
            if not files or any(not re.fullmatch("[a-z0-9]+[.][a-z0-9]+", f) for f in files):
                raise ValueError("Invalid Bluetooth firmware name")
            manifest["directory"] = "qca"
        else:
            directory = manifest["directory"]
            if not re.fullmatch(r"[a-zA-Z0-9_.-]+(/[a-zA-Z0-9_.-]+)*", directory) or ".." in directory:
                raise ValueError("Invalid firmware directory")
            if set(files) not in ({"board-2.bin", "amss.bin", "m3.bin"},
                                  {"board-2.bin", "firmware-2.bin"}):
                raise ValueError("Expected split or API 2 Wi-Fi firmware")
        return manifest

    def flags(self):
        wifi = self.chips["wifi"]
        bt = self.chips["bluetooth"]
        manifest = self.manifest("wifi")
        directory = manifest["directory"]
        files = self.manifest("bluetooth")["files"]
        names = ",".join(f'"qca/{f}"' for f in sorted(files))
        return [
            "-DQW_WIFI_API2=" + str(int("firmware-2.bin" in manifest["files"])),
            f"-DQBT_SOC_TYPE=QCA_{bt.upper()}",
            f"-DQW_BT_FIRMWARE_NAMES={names}",
            f'-DQW_MODEL_HEADER="{self.name}.h"',
            f'-DQW_STATION_HEADER="{wifi}/Station.h"',
            f'-DQW_IDENTITY_HEADER="{wifi}/Identity.h"',
            f'-DQW_CONTROLLER_HEADER="{bt}/Controller.h"',
            f'-DQW_WIFI_NAME="{wifi.upper()}"',
            f'-DQCOM_WIFI_FIRMWARE_PREFIX="firmware/{directory}"',
        ]
