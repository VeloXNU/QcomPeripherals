"""Reject mismatched station targets before signing or replacing an existing file."""
import hashlib
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "adapters/xnu-11417"))
import station18


def test_rejections():
    with TemporaryDirectory() as work, patch.object(station18, "driver", Path(work)), \
            patch.object(station18.subprocess, "run") as sign:
        root = Path(work)
        build = root / "out/wpa-ios18"
        (build / "bin").mkdir(parents=True)
        product = build / "bin/wpa_supplicant"
        product.write_bytes(b"test")
        source = root / "adapter.c"
        source.write_bytes(b"source")
        current = dict(built=True, profile="ios18", binary_sha256=station18.digest(product),
                       adapter_sha256={"adapter.c": station18.digest(source)})
        dest = root / "previous"
        dest.write_bytes(b"previous")
        for change in (dict(profile="ios27"), dict(built=False),
                       dict(binary_sha256=hashlib.sha256(b"other").hexdigest()),
                       dict(adapter_sha256={"adapter.c": "old"})):
            (build / "report.json").write_text(json.dumps({**current, **change}))
            try:
                station18.stage_station(dest)
            except ValueError:
                pass
            else:
                raise AssertionError(change)
            assert dest.read_bytes() == b"previous"
            sign.assert_not_called()


if __name__ == "__main__":
    test_rejections()
