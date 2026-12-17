"""Build the audio module and server plug-in separately from wireless."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import xnu
from audio_model import AudioModel, audio_models

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--ios", required=True, choices=("18", "27"))
parser.add_argument("--model", required=True, choices=audio_models())
args = parser.parse_args()
model = AudioModel(args.model)
legacy = args.ios == "18"
out = root / "out" / ("22G100" if legacy else "24A446") / "audio" / args.model
out.mkdir(parents=True, exist_ok=True)
objdir = xnu.OBJ_DIR if legacy else xnu.KIMI_TREE / "build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837"
tree = xnu.XNU_SRC if legacy else xnu.KIMI_TREE / ".cache/xnu-work"
paths = ["audio/kernel", "audio/dsp", model.amplifier.parent, model.platform, "platform/qcom/adsp", "platform/sm8550", "models"]
inc = ["-I" + str(root / p) for p in paths] + ["-I" + str(tree / "osfmk")]
objects = []
# GENI, RPMh and FAT are supplied by the platform kernel.
transport = ["platform/qcom/adsp/" + name + ".c" for name in
             ("QcomMdt", "QcomGlink", "QcomQmp", "QcomSmem", "QcomSmp2p", "AdspFirmware")]
for path in (*transport, model.platform / "AdspProbe.cpp", "audio/dsp/QcomGpr.c", "audio/dsp/QcomAudioReach.c", model.amplifier,
             "audio/kernel/QcomAudioService.cpp", model.platform / "AudioProbe.cpp"):
    src = root / path
    obj = out / (src.stem + ".o")
    record = xnu.load_cmd_json(objdir / ("iokit/DEVELOPMENT/IOPlatformExpert.cpo.json"
        if src.suffix == ".cpp" else "bsd/DEVELOPMENT/kern_exec.o.json"))
    cmd = xnu.build_compile_cmd(record, src, obj, inc, model.flags)
    subprocess.run(cmd, cwd=record["directory"], check=True)
    if src.stem == "QcomAudioService":
        subprocess.run(["/opt/homebrew/opt/llvm/bin/llvm-objcopy",
                        "--remove-section=__DATA,__mod_init_func",
                        "--globalize-symbol=__GLOBAL__sub_I_QcomAudioService.cpp", obj], check=True)
    objects.append(obj)
module = out / "Audio.o"
subprocess.run(["xcrun", "ld", "-r", "-arch", "arm64e", *objects, "-o", module], check=True)
imports = subprocess.check_output(["xcrun", "nm", "-u", module], text=True)
(out / "imports.txt").write_text(imports)
if "__GLOBAL__sub_I_QcomAudioService.cpp" in imports:
    raise SystemExit("Missing audio service initializer")
print(module, flush=True)

def sdk(name):
    return Path(subprocess.check_output(["xcrun", "--sdk", name, "--show-sdk-path"], text=True).strip())

# CoreAudio declares the server ABI in the macOS SDK. Link only iPhoneOS libraries.
hal = root / "audio/hal"
bundle = out / "QcomAudio.driver"
shutil.rmtree(bundle, ignore_errors=True)
bundle.mkdir(parents=True)
acoustic_id = "2028"
with tempfile.TemporaryDirectory() as tmp:
    headers = Path(tmp) / "CoreAudio"
    headers.mkdir()
    mac = sdk("macosx") / "System/Library/Frameworks/CoreAudio.framework/Headers"
    for name in ("AudioServerPlugIn.h", "AudioHardwareBase.h", "AudioHardware.h"):
        (headers / name).symlink_to(mac / name)
    subprocess.run(["xcrun", "clang", "-target", f"arm64e-apple-ios{args.ios}.0",
                    "-isysroot", sdk("iphoneos"), "-I", tmp, "-I", root / "audio/kernel",
                    f"-DQCOM_AUDIO_ACOUSTIC_ID={acoustic_id}",
                    "-O2", "-Wall", "-Wextra", "-Werror", "-bundle", "-fvisibility=hidden",
                    "-framework", "CoreFoundation", "-framework", "IOKit",
                    hal / "QcomAudioPlugIn.c", "-o", bundle / "QcomAudio"], check=True)
shutil.copyfile(hal / "Info.plist", bundle / "Info.plist")
subprocess.run(["codesign", "--force", "--sign", "-", "--pagesize", "4096",
                "--identifier", "org.unixnu.qcom.audio", str(bundle)], check=True)
subprocess.run(["codesign", "--verify", "--strict", str(bundle)], check=True)
detail = subprocess.run(["codesign", "--display", "--verbose=4", str(bundle)],
                        capture_output=True, text=True, check=True).stderr
cdhash = re.search(r"^CDHash=([0-9a-f]{40})$", detail, re.M).group(1)
(out / "trust.json").write_text(json.dumps({"cdhash": cdhash}, indent=2) + "\n")
print(bundle, "CDHash", cdhash)
