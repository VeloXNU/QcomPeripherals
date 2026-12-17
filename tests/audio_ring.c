#include <assert.h>
#include "../audio/hal/CaptureRing.h"

int main(void) {
    const uint32_t both = QcomAudioInputRunning | QcomAudioOutputRunning;
    assert(!qcom_input_requested(QcomAudioOutputRunning, 1, 2, 250));
    assert(!qcom_input_requested(both, 0, 2, 250));
    assert(!qcom_input_requested(both, 3, 2, 250));
    assert(qcom_input_requested(both, 1, 250, 250));
    assert(!qcom_input_requested(both, 1, 251, 250));
    enum { N = QCOM_AUDIO_RING_FRAMES };
    static int16_t ring[N];
    float f[3];
    ring[N-1] = -32768;
    ring[0] = 16384;
    ring[1] = 8192;
    assert(!readCapture(f, ring, N-1, 3, N+2));
    assert(f[0] == -1 && f[1] == .5 && f[2] == .25);
    assert(readCapture(f, ring, 0, 2, N+1));
    assert(f[0] == 0 && f[1] == .25);
    assert(readCapture(f, ring, N, 2, N+1));
    assert(f[0] == .5 && f[1] == 0);
    assert(readCapture(f, ring, UINT64_MAX, 2, 1));
    assert(f[0] == 0 && f[1] == 0);
}
