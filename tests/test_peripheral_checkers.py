"""Host unit tests for peripheral model selection and Phase 4 log checkers."""
import importlib.util
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

from peripheral_model import PeripheralModel, peripheral_models


def load_checker(name):
    path = ROOT / "tools" / name
    spec = importlib.util.spec_from_file_location(name.replace("-", "_").removesuffix(".py"), path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


assert "qvanise" in peripheral_models()
m = PeripheralModel("qvanise")
flags = m.flags()
assert "-DQP_PERIPHERAL_SOC_SM8650=1" in flags
assert "-DQP_BATTMGR_STANDARD=1" in flags
assert "-DQP_HAPTICS_NONE=1" in flags
assert "-DQP_SENSORS_FASTRPC=1" in flags

ev = {"panic": False, "a_panic": False, "meta_panic": False}

thermal = load_checker("check-thermal.py")
msg = thermal.check(
    ev,
    "QP_THERMAL soc=sm8650 n=3 v=2010000/2010000/2010000 active=40 "
    "cpu=45200 gpu=39100 cpuss=42000 ddr=37400 nsp=40100 aoss=35900 peak=45200 over=0/0/0\n",
)
assert "sm8650" in msg and "45.2C" in msg

battery = load_checker("check-battery.py")
msg = battery.check(
    ev,
    "QP_BATTERY pct=82 mv=4210 ma=450 temp=2950 ext=1 chg=1 full=0 cyc=12 raw=3100 max=4000 design=4100 usb=1/6/9000\n",
)
assert "pct=82%" in msg and "4210mV" in msg

sensors = load_checker("check-sensors.py")
msg = sensors.check(
    ev,
    "QP_QRTR stage=3 node=5 svcs=2 text=190:1 40:101\n"
    "QP_SSC lookup=4 sub=4 ack=4 status=0x0 types=0xf found=0xf reason=0x0 event=1025\n"
    "QP_SENSOR stream=als n=1 cnt=3 ts=19200000 v=125000,0,0\n",
)
assert "found=0xf" in msg and "'als'" in msg

registry = load_checker("check-registry.py")
msg = registry.check(
    ev,
    "QP_REGISTRY reason=thermal wifi=init bt=init audio=init battery=init thermal=ready sensor=init backlight=ready haptics=disabled\n"
    "QP_REGISTRY reason=wifi wifi=ready bt=ready audio=ready battery=ready thermal=ready sensor=ready backlight=ready haptics=disabled\n",
)
assert "snapshots=2" in msg and "last_reason=wifi" in msg

print("Peripheral model and Phase 4/5 checker tests passed")
