from pathlib import Path
import runpy

check = runpy.run_path(str(Path(__file__).resolve().parents[1] / "tools/check-audio.py"))["check"]
evidence = dict(panic=False, a_panic=False, meta_panic=False, markers={"A.gpu_hfi_table": True})
log = "NT01_GMU_GATE waited=280ms adsp=13 wdp=0\nQP_AUDIO stage=52 status=1\n"
amps = "".join(f"QP_AUDIO amp addr={addr} read=1 id=2113\n" for addr in range(34, 38))
assert "88261" in check(evidence, log + amps, True)
assert check(evidence, log + "QP_AUDIO GPR ready status=1 answers=1", False)
for bad in ("", amps.replace("37", "36"), amps.replace("2113", "0000"),
            amps.replace("read=1", "read=0"), amps + "QP_AUDIO_IN start"):
    try:
        check(evidence, log + bad, True)
    except ValueError:
        continue
    raise AssertionError(bad)
for key in ("panic", "a_panic", "meta_panic"):
    try:
        check(dict(evidence, **{key: True}), log + amps, True)
    except ValueError:
        continue
    raise AssertionError(key)

full_ok = (
    "NT01_GMU_GATE waited=280ms adsp=13 wdp=0\n"
    "QP_AUDIO_HAL=5/0\n"
    "QP_AUDIO_SVC st=1\n"
    "QP_MIC dev=1 efuse=0xa id=0x0223 ms=52\n"
    "QP_AUDIO ready st=60 status=0 amps=f lock=0 err=0 smmu=7 bus=3000021 svc=1 mic=9 cap=7 ms=2294\n"
    "QP_AUDIO_UC open=1\n"
    "QP_AUDIO_OUT start\n"
    "QP_AW_UP[0] bck=32fs st=0311 int=0100 sc=3240 sc2=0000\n"
    "QP_AW_UP[1] bck=32fs st=0311 int=0100 sc=3240 sc2=0000\n"
    "QP_AW_UP[2] bck=32fs st=0311 int=0100 sc=3240 sc2=0000\n"
    "QP_AW_UP[3] bck=32fs st=0311 int=0100 sc=3240 sc2=0000\n"
    "QP_AUDIO_IN start ok=1 prep=0/0 st=0/0\n"
    "QP_AUDIO_DIAG tag=out open=1 req=2 ref=0 maps=3 peak=0x12340055 out_f=48000 in_f=24000 late=0 holes=0 loads=1 unk=0 vol=1000/1 mix=12000 wr=50 inmiss=0 clk=19200000/0 resync=0\n"
)
assert "full audio ready" in check(evidence, full_ok, False, full=True)
assert "full audio ready" in check(evidence, full_ok, False, full=True, require_io=True)
for needle in ("QP_AUDIO_HAL=5/0", "QP_AUDIO_UC open=1", "QP_MIC dev=1"):
    try:
        check(evidence, full_ok.replace(needle, ""), False, full=True)
    except ValueError:
        continue
    raise AssertionError(needle)
for bad_io in (
    full_ok.replace("out_f=48000", "out_f=0"),
    full_ok.replace("in_f=24000", "in_f=0"),
    full_ok.replace("QP_AW_UP[3] bck=32fs st=0311", "QP_AW_UP[3] bck=32fs st=0000"),
):
    try:
        check(evidence, bad_io, False, full=True, require_io=True)
    except ValueError:
        continue
    raise AssertionError(bad_io)
print("PASS audio boot evidence rejection")
