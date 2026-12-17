#!/usr/bin/env python3
"""Compatibility entry point for the integrated supplicant and reconnect fixture."""
import argparse
import subprocess
import sys
from pathlib import Path

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    subprocess.run([sys.executable, args.driver / "tools/test-supplicant.py",
                    "--out", args.out], check=True)
