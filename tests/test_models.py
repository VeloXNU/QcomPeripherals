"""Verify role selection independently from the product name and iOS release."""
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from radio_model import RadioModel, models

for name in models():
    model = RadioModel(name)
    assert model.flags()
    for role in ("wifi", "bluetooth"):
        assert model.manifest(role)["files"]

with TemporaryDirectory() as temp:
    root = Path(temp)
    for role, chip, headers in (
        ("wifi", "station_a", ("Identity.h", "Station.h")),
        ("bluetooth", "uart_b", ("Controller.h",)),
    ):
        path = root / "chips" / chip
        (path / "firmware").mkdir(parents=True)
        names = ("board-2.bin", "firmware-2.bin") if role == "wifi" else ("mock.bin",)
        manifest = dict(directory="ath12k/TEST/rev1", files=dict.fromkeys(names, {}))
        (path / "firmware" / (role + ".json")).write_text(json.dumps(manifest))
        for h in headers:
            (path / h).touch()
    (root / "models").mkdir()
    spec = root / "models/test.json"
    spec.with_suffix(".h").touch()
    spec.write_text(json.dumps(dict(wifi="station_a", bluetooth="uart_b")))
    flags = RadioModel("test", root).flags()
    assert '-DQW_CONTROLLER_HEADER="uart_b/Controller.h"' in flags
    assert '-DQW_IDENTITY_HEADER="station_a/Identity.h"' in flags
    assert '-DQW_STATION_HEADER="station_a/Station.h"' in flags
    # Resolve a genuine mixed setup without registering a fictitious board.
    from radio_model import ROOT
    for chip in ("wcn7850", "wcn6855", "qcn9274"):
        (root / "chips" / chip).symlink_to(ROOT / "chips" / chip, target_is_directory=True)
    spec.write_text(json.dumps(dict(wifi="wcn7850", bluetooth="wcn6855")))
    flags = RadioModel("test", root).flags()
    assert '-DQBT_SOC_TYPE=QCA_WCN6855' in flags
    assert '-DQW_STATION_HEADER="wcn7850/Station.h"' in flags
    names = next(flag for flag in flags if flag.startswith("-DQW_BT_FIRMWARE_NAMES="))
    assert 'qca/hpbtfw21.tlv' in names and 'qca/hmtbtfw20.tlv' not in names
    assert "-DQW_WIFI_API2=0" in flags
    spec.write_text(json.dumps(dict(wifi="qcn9274", bluetooth="wcn6855")))
    flags = RadioModel("test", root).flags()
    assert "-DQW_WIFI_API2=1" in flags
    assert '-DQW_IDENTITY_HEADER="qcn9274/Identity.h"' in flags
    for invalid in ("station_a", "../uart_b", "unsupported"):
        spec.write_text(json.dumps(dict(wifi="station_a", bluetooth=invalid)))
        try:
            RadioModel("test", root)
        except ValueError:
            continue
        raise AssertionError(invalid)
print("Model selection and independent station / HCI bindings passed")
