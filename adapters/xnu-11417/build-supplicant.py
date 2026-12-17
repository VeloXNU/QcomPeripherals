#!/usr/bin/env python3
"""The 22G100 adapter selects iOS 18 in the common station builder."""
from pathlib import Path
import subprocess
import sys

if __name__ == "__main__":
    builder = Path(__file__).resolve().parents[2] / "drivers/Ath12kWifi/tools/build-supplicant.py"
    subprocess.run([sys.executable, builder, *sys.argv[1:], "--ios-version", "18"], check=True)
