"""Stage a verified 22G100 station executable independently of the OS image."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

name = "org.unixnu.wifi.supplicant"
driver = Path(__file__).resolve().parents[2] / "drivers/Ath12kWifi"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def stage_station(destination):
    build = driver / "out/wpa-ios18"
    report = json.loads((build / "report.json").read_text())
    if report.get("profile") != "ios18" or not report.get("built"):
        raise ValueError("Rebuild the station for iOS 18")
    for relative, expected in report["adapter_sha256"].items():
        if digest(driver / relative) != expected:
            raise ValueError(f"Station input changed: {relative}")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=destination.parent) as tmp:
        binary = Path(tmp) / destination.name
        binary.write_bytes((build / "bin/wpa_supplicant").read_bytes())
        if digest(binary) != report["binary_sha256"]:
            raise ValueError("Station binary does not match the iOS 18 build")
        binary.chmod(0o755)
        subprocess.run(["codesign", "--force", "--sign", "-", "--pagesize", "4096",
                        "--identifier", name, binary], check=True)
        subprocess.run(["codesign", "--verify", "--strict", binary], check=True)
        binary.replace(destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="New station output directory")
    directory = parser.parse_args().directory
    directory.mkdir(parents=True, exist_ok=False)
    stage_station(directory / "unixnu-wpa_supplicant")
