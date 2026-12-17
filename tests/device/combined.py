"""Emit the tested iPadOS 18 gesture sequence without submitting a device job."""
from pathlib import Path
import argparse
import sys

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--original-timing", action="store_true",
                    help="reproduce the 0x6baa251d capture without a trailing health window")
parser.add_argument("--reconnect-load", action="store_true", help="three power cycles during continuous downloads")
args = parser.parse_args()
here = Path(__file__).resolve().parent
root = here.parents[1]
fps = root.parent / "nt01-ipados18/hw/scripts/repro_5scenes_home_swipe.txt"


def before(text, marker):
    if text.count(marker) != 1:
        raise ValueError("Missing or ambiguous gesture boundary: " + marker)
    return text.partition(marker)[0]


# Reuse the original timing. Stay on the Wi-Fi page after automatic rejoin,
# then switch to Bluetooth via the sidebar without reopening Settings.
wifi = before((here / "qw18_reconnect.txt").read_text(), "tap 28790 5505 8\n")
bluetooth = (here.parent / "qw18_bt_settings.txt").read_text()
sidebar = "screenshot qw_bt_sidebar 2 0\n"
bluetooth = bluetooth[len(before(bluetooth, sidebar)):]
if not args.original_timing:
    # The controller logs at most 15 s apart while powered. Reserve the
    # final 17 s for a sample after the screenshot, within the same budget.
    wifi = wifi.replace("sleep 30000\n", "sleep 13000\n")
    bluetooth = bluetooth.replace("end_phase\n", "end_phase\nsleep 17000\n")
if args.reconnect_load:
    if args.original_timing:
        parser.error("reconnect-load requires the short reconnection timing")
    prefix, marker, tail = wifi.partition("screenshot qw_autojoin 2 0\n")
    if not marker or tail.count("tap ") != 2:
        raise ValueError("Missing Wi-Fi toggle pair")
    wifi = prefix + marker + "".join(tail.replace("qw_disabled", f"qw_off_{i}").replace(
        "qw_enabled", f"qw_on_{i}") for i in range(1, 4))
    sys.stdout.write(fps.read_text() + wifi + "end_phase\nsleep 8000\n")
    sys.exit(0)
script = fps.read_text() + wifi + "end_phase\nphase BT_SETTINGS\n" + bluetooth
if script.count("screenshot ") != 10 or script.count("phase ") != 6:
    raise ValueError("Unexpected phase or screenshot layout")
sys.stdout.write(script)
