"""Resolve peripheral subsystem hardware bindings from a board model manifest."""

from pathlib import Path
import json
import re

ROOT = Path(__file__).resolve().parents[1]


def peripheral_models(root=ROOT):
    return sorted(
        p.stem
        for p in (root / "models").glob("*.json")
        if "peripherals" in json.loads(p.read_text())
    )


class PeripheralModel:
    VALID_SOCS = ("sm8550", "sm8650")
    VALID_PROFILES = ("standard", "xiaomi-dual-gauge")
    VALID_HAPTICS = ("none", "hv-haptics")

    def __init__(self, name, root=ROOT):
        if not re.fullmatch("[a-z0-9_]+", name) or name not in peripheral_models(root):
            raise ValueError(f"No peripheral configuration for {name}")
        self.name = name
        self.root = root
        data = json.loads((root / "models" / f"{name}.json").read_text())
        self.wifi = data.get("wifi", "unknown")
        self.bluetooth = data.get("bluetooth", "unknown")
        self.peripherals = data["peripherals"]

        self.soc = self.peripherals.get("soc", "")
        if self.soc not in self.VALID_SOCS:
            raise ValueError(f"Unsupported peripheral SoC {self.soc!r}")

        battery = self.peripherals.get("battery")
        if not isinstance(battery, dict) or battery.get("driver") != "qcom-pmic-glink":
            raise ValueError(f"Unsupported battery driver config: {battery!r}")
        self.battery_profile = battery.get("profile", "standard")
        if self.battery_profile not in self.VALID_PROFILES:
            raise ValueError(f"Unsupported battery profile {self.battery_profile!r}")

        thermal = self.peripherals.get("thermal")
        if not isinstance(thermal, dict) or thermal.get("driver") != "qcom-tsens-v2":
            raise ValueError(f"Unsupported thermal driver config: {thermal!r}")
        self.thermal_soc = thermal.get("soc", self.soc)
        if self.thermal_soc not in self.VALID_SOCS:
            raise ValueError(f"Unsupported thermal SoC {self.thermal_soc!r}")

        sensors = self.peripherals.get("sensors")
        if not isinstance(sensors, dict) or sensors.get("driver") != "adsp-see":
            raise ValueError(f"Unsupported sensors driver config: {sensors!r}")
        self.sensors_fastrpc = bool(sensors.get("fastrpc", False))

        self.backlight = self.peripherals.get("backlight", "dpu-dcs")
        if self.backlight != "dpu-dcs":
            raise ValueError(f"Unsupported backlight driver {self.backlight!r}")

        self.haptics = self.peripherals.get("haptics", "none")
        if self.haptics not in self.VALID_HAPTICS:
            raise ValueError(f"Unsupported haptics config {self.haptics!r}")

    def flags(self):
        flags = [
            f"-DQP_PERIPHERAL_SOC_{self.soc.upper()}=1",
            f"-DQP_THERMAL_SOC_{self.thermal_soc.upper()}=1",
            "-DQP_BATTMGR_STANDARD=1"
            if self.battery_profile == "standard"
            else "-DQP_BATTMGR_XIAOMI_DUAL_GAUGE=1",
            f"-DQP_SENSORS_FASTRPC={1 if self.sensors_fastrpc else 0}",
            "-DQP_HAPTICS_NONE=1"
            if self.haptics == "none"
            else "-DQP_HAPTICS_HV_HAPTICS=1",
            f'-DQP_MODEL_NAME="{self.name}"',
            f'-DQP_CHIP_WIFI="{self.wifi}"',
            f'-DQP_CHIP_BT="{self.bluetooth}"',
        ]
        return flags
