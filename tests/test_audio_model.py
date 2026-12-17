from pathlib import Path
import sys
import json
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from audio_model import AudioModel, ROOT, audio_models

for name in audio_models():
    target = AudioModel(name)
    assert (ROOT / target.amplifier).is_file()
    assert (ROOT / target.platform / "AdspProbe.cpp").is_file()
    assert (ROOT / target.platform / "AudioProbe.cpp").is_file()

with TemporaryDirectory() as tmp:
    root = Path(tmp)
    models = root / "models"
    models.mkdir()
    spec = models / "alternate.json"
    spec.write_text('{}')
    assert not audio_models(root)
    route = dict(soc="sm8650", amplifier="aw882xx", codec="wcd939x")
    def reject():
        try:
            AudioModel("alternate", root)
        except ValueError:
            return
        raise AssertionError("Unexpected fallback to a different hardware route")
    spec.write_text(json.dumps(dict(audio=route)))
    reject()
    for role in ("audio", "adsp"):
        (models / f"alternate_{role}.h").touch()
    selected = AudioModel("alternate", root)
    assert selected.amplifier.name == "Aw882xx.c"
    assert all("alternate_" in flag for flag in selected.flags)
    for field in route:
        spec.write_text(json.dumps(dict(audio={**route, field: "unknown"})))
        reject()
print("PASS audio model routing and unknown hardware rejection")
