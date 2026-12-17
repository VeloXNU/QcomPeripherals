#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p out
d=$(mktemp -d out/audio-tests.XXXXXX)
check() {
    local name=$1
    shift
    clang -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined "$@" -o "$d/$name"
    "$d/$name"
}
check gpr audio/dsp/tests/gpr_host.c audio/dsp/QcomGpr.c
check graph audio/dsp/tests/audioreach_host.c audio/dsp/{QcomGpr,QcomAudioReach}.c
check amps chips/aw882xx/{tests/aw882xx_host,Aw882xx}.c
check adsp platform/qcom/adsp/{tests/qcom_adsp_host,QcomMdt,QcomSmem,QcomSmp2p,QcomGlink,QcomQmp,QcomRpmh}.c
check clock audio/dsp/tests/clock_host.c
check capture -Iaudio/kernel tests/audio_ring.c
python3 tests/test_audio_model.py
python3 tests/test_audio_evidence.py
