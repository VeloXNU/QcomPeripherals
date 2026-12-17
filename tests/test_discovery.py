"""Require controller-side LE evidence independently of boot markers."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

checker = Path(__file__).resolve().parents[1] / "tools/check-bluetooth.py"
startup = """ctl_register com.apple.uart.sk.bluetooth error=0
QW_BT ready en=1 err=0 test baud=3200000 fw=test
QW_BT publish err=0
bluetooth sk] connect unit=1 pid=78
bluetooth sk] channel spec uart error=0
"""


def check(commands, reports, expected, extra="", errors="0/0", property_check=False, probe=False, acl=None, require_acl=False):
    acl_field = f" acl={acl}" if acl is not None else ""
    sample = (f"QW_BT live st=2 svc=1 act=2/0/1/1 tx=2400 rx=700 irq=16 "
              f"disc={commands} rep={reports}{acl_field} err={errors}\n")
    with TemporaryDirectory() as folder:
        Path(folder, "usb-kernel.log").write_text(startup + sample + extra)
        result = subprocess.run([sys.executable, checker, folder, "--require-le",
                                 *(["--require-test-service"] if probe else []),
                                 *(["--require-le-property"] if property_check else []),
                                 *(["--require-acl"] if require_acl else [])],
                                text=True, capture_output=True)
        assert result.returncode == int(not expected), result.stdout + result.stderr
        assert "Traceback" not in result.stderr


check("0/1/1/0/0", "0/1/0", True)
check("0/0/0/1/1", "0/0/3", True)
check("0/0/0/1/1", "0/0/3", True, acl="5/7")
check("0/0/0/1/1", "0/0/3", True, acl="5/7", require_acl=True)
check("0/0/0/1/1", "0/0/3", False, acl="0/7", require_acl=True)
check("0/0/0/1/1", "0/0/3", False, acl="5/0", require_acl=True)
check("0/0/0/1/1", "0/0/3", False, acl=None, require_acl=True)
check("1/0/0/0/0", "4/0/0", False)
check("1/0/0/1/1", "4/0/0", False)
check("0/1/0/0/1", "0/1/0", False)
check("0/0/0/1/1", "0/0/1", False, errors="0/1")
check("0/0/0/1/1", "0/0/1", False, "QW_BT exit bluetoothd[78] status=0x100")
check("0/0/0/1/1", "0/0/1", False, "QW_BT close replies=54")
prop = "QW_BT_PROP bluetoothd[78] product bluetooth-le ok=1\n"
for evidence in ("", prop.replace("78", "79"), prop.replace("ok=1", "ok=0"),
                 prop + prop.replace("ok=1", "ok=0"), prop.replace("-le ", "-lea2 ")):
    check("0/0/0/1/1", "0/0/1", False, evidence, property_check=True)
check("0/0/0/1/1", "0/0/1", True, prop, property_check=True)
report = "test-service complete=2 uuid128=1 match=1 connectable=1 fragment=0 malformed=0\n"
for detail, ok in (("", False), (report*2, True),
                   (report.replace("connectable=1", "connectable=0"), False),
                   (report.replace("match=1", "match=0"), False),
                   (report + report.replace("complete=2", "complete=1"), False)):
    check("0/0/0/1/1", "0/0/2", ok, extra=detail, probe=True)
print("Controller discovery evidence checks passed")
