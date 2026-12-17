// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "../../audio/Audio.h"
#include "../../display/Backlight.h"
#include "../../haptics/Haptics.h"
#include "../../power/Battery.h"
#include "../../sensors/Sensor.h"
#include "../../include/PeripheralRegistry.h"
#include <cassert>

using namespace peripherals;
struct Fake {
    static constexpr unsigned maxPulseMs = 100;
    static inline unsigned calls = 0;
    static Result start(AudioPath, PcmFormat) { ++calls; return Result::ok; }
    static Result stop(AudioPath) { return Result::ok; }
    static Result capture(PcmFormat, void*, size_t) { ++calls; return Result::busy; }
    static Result play(PcmFormat, const void*, size_t) { ++calls; return Result::ok; }
    static Result enable(uint32_t) { ++calls; return Result::ok; }
    static Result disable() { return Result::ok; }
    static Result read(Sample<AmbientLight>& s) { s = {500, {1000}}; return Result::ok; }
    static Result setBrightness(uint16_t value) {
        ++calls; return value == fullScale ? Result::ok : Result::unsupported;
    }
    static Result pulse(uint16_t, uint32_t) { ++calls; return Result::ok; }
    static Result stop() { return Result::ok; }
    static inline uint16_t charge = 5000;
    static Result read(BatteryStatus& s) { s = {charge,3800,ChargeState::idle}; return Result::ok; }
};
int main() {
    using Light = Sensor<Fake, AmbientLight>;
    PcmFormat pcm{48000,2,2};
    char data[8]{};
    assert(Codec<Fake>::start(AudioPath::speaker, {}) == Result::invalid);
    assert(Microphone<Fake>::capture(pcm, nullptr, 8) == Result::invalid);
    assert(Speaker<Fake>::play(pcm, data, 7) == Result::invalid);
    assert(Light::enable(0) == Result::invalid);
    assert(Backlight<Fake>::set(65536) == Result::invalid);
    assert(Haptics<Fake>::pulse(1000,101) == Result::invalid);
    assert(Fake::calls == 0);
    assert(Codec<Fake>::start(AudioPath::speaker, pcm) == Result::ok);
    assert(Speaker<Fake>::play(pcm, data, 8) == Result::ok);
    assert(Codec<Fake>::stop(AudioPath::speaker) == Result::ok);
    assert(Microphone<Fake>::capture(pcm, data, 8) == Result::busy);
    Sample<AmbientLight> sample{};
    assert(Light::enable(50000) == Result::ok);
    assert(Light::read(sample) == Result::ok && sample.value.millilux == 1000);
    assert(Light::disable() == Result::ok);
    assert(Backlight<Fake>::set(fullScale) == Result::ok);
    assert(Haptics<Fake>::pulse(1000,100) == Result::ok);
    assert(Haptics<Fake>::stop() == Result::ok);
    assert(Fake::calls == 6);
    BatteryStatus status{};
    assert(Battery<Fake>::read(status) == Result::ok && status.charge == 5000);
    Fake::charge = fullScale + 1;
    assert(Battery<Fake>::read(status) == Result::ioError && status.charge == 5000);

    PeripheralRegistry<3> registry;
    assert(registry.capacity() == 3 && registry.count() == 0);
    assert(registry.at(0) == nullptr && registry.find(PeripheralKind::wifi) == nullptr);
    assert(registry.registerSlot(PeripheralKind::wifi, nullptr, "wcn7850") == Result::invalid);
    assert(registry.registerSlot(PeripheralKind::wifi, "wifi", "") == Result::invalid);
    assert(registry.registerSlot(PeripheralKind::wifi, "wifi", "wcn7850") == Result::ok);
    assert(registry.registerSlot(PeripheralKind::wifi, "wifi2", "wcn7850") == Result::busy);
    assert(registry.registerSlot(PeripheralKind::bluetooth, "bt", "wcn7850") == Result::ok);
    assert(registry.registerSlot(PeripheralKind::audio, "audio", "sm8650") == Result::ok);
    assert(registry.registerSlot(PeripheralKind::sensor, "als", "stk3a8x") == Result::unavailable);
    assert(registry.count() == 3);
    assert(registry.update(PeripheralKind::sensor, PeripheralState::ready, Result::ok) == Result::unavailable);
    assert(registry.update(PeripheralKind::audio, PeripheralState::probing, Result::ok, 13) == Result::ok);
    const PeripheralStatus *audioEntry = registry.find(PeripheralKind::audio);
    assert(audioEntry && audioEntry->state == PeripheralState::probing && audioEntry->detail == 13);
    assert(registry.update(PeripheralKind::audio, PeripheralState::ready, Result::ok, 52) == Result::ok);
    assert(registry.at(2) == audioEntry && audioEntry->state == PeripheralState::ready && audioEntry->detail == 52);
    return 0;
}
