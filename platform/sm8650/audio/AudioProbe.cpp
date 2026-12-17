// SPDX-License-Identifier: BSD-2-Clause-Patent
// SM8650 audio routing, DSP transport and PCM queues. Model header selects wiring.
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#include <libkern/c++/OSSharedPtr.h>
#include <kern/thread.h>
#include <kern/clock.h>
#include <pexpert/pexpert.h>
#include "AppsSmmuLock.h"
#include <string.h>
extern "C" {
#include "QcomAdsp.h"
#include "QcomGpr.h"
#include "QcomAudioReach.h"
#include "Aw882xx.h"
#include "GeniI2c.h"
#include "AudioResources.h"
#include "SmmuBypass.h"
#include "QcomRpmh.h"
#include "QcomAudioAbi.h"
#include "AudioClock.h"
}
#include <IOKit/IOService.h>
#include <libkern/OSKextLib.h>
#include <mach/kmod.h>

extern kmod_info_t g_kernel_kmod_info;
extern "C" void native_audio_service_static_init(void) __asm__("__GLOBAL__sub_I_QcomAudioService.cpp");
extern "C" void qcom_audio_service_start(void);
extern "C" bool sm8550_gcc_update32(volatile uint32_t *,uint32_t,uint32_t) __attribute__((weak_import));

extern "C" QcomAdspChannel *qcom_adsp_channel(const char *, uint32_t, uint32_t, int, const QcomAdspClient *, void *) __attribute__((weak_import));
extern "C" int qcom_adsp_send(QcomAdspChannel *, const void *, uint32_t) __attribute__((weak_import));
extern "C" void qp_registry_set(uint8_t kind, uint8_t state, int32_t result, int32_t detail) __attribute__((weak_import));
extern "C" void qp_registry_log(const char *reason) __attribute__((weak_import));
// [0] stage (see the list above, x10 for sub-steps, 60 serving; negative: the step that failed), [1] last DSP status, [2] DSP
// answers, [3] buffer map handle, [4] periods sent, [5] periods returned, [6] amplifiers identified (bit per amplifier),
// [7] amplifiers with the PLL locked, [8] amplifiers reporting errors, [9] SMMU result (bit per stream, or an error code << 8),
// [10] bus 0 engine (proto << 24 | clock config), [11] bus 1 engine, [12] last opcode received, [13] I2C failures,
// [14] output starts | stops << 16, [15] ms from start to serving
extern "C" {volatile int32_t native_audio_stats[16];}
extern "C" {volatile int32_t native_audio_passed;}   // buffer answers command() passed on to handle()
// Per amplifier: device id, initial status / rev, post-up status, interrupt / EINT2. (6 slots kept for BootLog.c ABI.)
extern "C" {volatile uint32_t native_audio_amps[6][4];}
// The microphone path (audio bit 2, after the speaker graphs): [0] stage (positive progress, negative the step that failed), [1] last PRM
// status, [2] codec rail (bit 0 found, bit 1 voted), [3] TX SoundWire master version, [4] its link status, [5] device status register
// (2 bits per device number), [6] device 1 id bytes 5..4 | 3..0 low word, [7] high word, [8] the codec's efuse register, [9] its chip
// id registers, [10] TX macro MCLK control, [11] VA macro MCLK control, [12] master interrupt status, [13] component parameters,
// [14] reads that timed out, [15] ms the stage took
extern "C" {volatile int32_t native_mic_stats[16];}
// After the TX master start: TX macro 0x0/0x4/0x8/0x90, VA macro 0x0/0x4/0x80, master 0x4/0x18/0x1044/0x104c/0x5060/0x5064/0x5000, the TX
// SoundWire clock pin configuration, the slew register
extern "C" {volatile uint32_t native_mic_regs[16];}
extern "C" {volatile uint64_t native_audio_pa;}   // the DSP period buffer

namespace {
constexpr uint32_t kIntentSize = 512, kIntentCount = 20, kRing = 32, kMessage = 128;
constexpr uint32_t kPort = 0x2001;                   // our GPR port; every answer comes back to it
constexpr uint32_t kRate = QCOM_AUDIO_RATE, kChannels = QCOM_AUDIO_OUT_CHANNELS, kPeriodFrames = QCOM_AUDIO_PERIOD_FRAMES;
constexpr uint32_t kPeriodBytes = kPeriodFrames * kChannels * 2, kSlots = 8, kBufferBytes = 64 * 1024, kRingFrames = QCOM_AUDIO_RING_FRAMES;
// kLeadFrames: the least lead the plug-in is given (300 ms), so the audio server writes that far ahead. Its IO cycles come up to 157 ms
// late (i539: write-ahead -734..6738 frames with a 120 ms safety offset), and each late cycle was a gap; a run raises it when the DSP's
// queue needs more (syncPlayback).
constexpr uint32_t kInFlight = 4, kLeadFrames = 30 * kPeriodFrames, kKeepMs = 5000;
// Capture periods (mono) live in the second half of the DSP buffer; the microphone graphs start in this order and stop in reverse.
constexpr uint32_t kCapBytes = kPeriodFrames * 2, kCapOffset = 32 * 1024, kCapSlots = 8;
const uint32_t kMicUp[2] = {AR_SG_MIC, AR_SG_CAPTURE}, kMicDown[2] = {AR_SG_CAPTURE, AR_SG_MIC};
constexpr uint64_t kGcc = 0x00100000ULL, kTlmm = 0x0f100000ULL, kSmmu = 0x15000000ULL;
#include QP_AUDIO_MODEL
// GENI I2C at 400 kHz from 19.2 MHz (i2c-qcom-geni.c): divider 2, high 5, low 11, cycle 22.
constexpr uint32_t kSclCounters = 5u << 20 | 11u << 10 | 22u, kClkCfg = 2u << 4 | 1u;
struct Region {OSSharedPtr<IOMemoryMap> keep; uintptr_t va = 0;};
bool mapRegion(uint64_t phys, uint64_t length, Region &region, IOOptionBits cache = kIOMapInhibitCache) {
    IODeviceMemory *memory = IODeviceMemory::withRange(phys, length);
    if (!memory) return false;
    region.keep = OSSharedPtr<IOMemoryMap>(memory->map(kIOMapAnywhere | cache), OSNoRetain);
    memory->release();
    region.va = region.keep ? static_cast<uintptr_t>(region.keep->getVirtualAddress()) : 0;
    return region.va != 0;
}
uint32_t rd32(uintptr_t base, uint32_t reg) {return *reinterpret_cast<volatile uint32_t *>(base + reg);}
void wr32(uintptr_t base, uint32_t reg, uint32_t value) {
    *reinterpret_cast<volatile uint32_t *>(base + reg) = value;
    __asm__ volatile("dsb sy" ::: "memory");
}
void cacheClean(const void *p, size_t len) {
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    const size_t line = 4u << ((ctr >> 16) & 15);
    for (uintptr_t a = reinterpret_cast<uintptr_t>(p) & ~(line - 1), end = reinterpret_cast<uintptr_t>(p) + len; a < end; a += line)
        __asm__ volatile("dc cvac, %0" :: "r"(a) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
uint32_t ioRd(void *ctx, uint32_t reg) {return rd32(reinterpret_cast<uintptr_t>(ctx), reg);}
void ioWr(void *ctx, uint32_t reg, uint32_t value) {wr32(reinterpret_cast<uintptr_t>(ctx), reg, value);}
uint32_t smmuRd(void *ctx, unsigned o) {return rd32(reinterpret_cast<uintptr_t>(ctx), o);}
void smmuWr(void *ctx, unsigned o, uint32_t v) {wr32(reinterpret_cast<uintptr_t>(ctx), o, v);}
int32_t smmuErrorCode(const char *e) {
    static const char *const names[] = {"SMMU AArch64 stage 1 unsupported", "DMA exceeds SMMU address width", "unsupported SMMU geometry",
        "conflicting stream mapping", "reserved context bank is not a bypass bank", "no free stream-match group",
        "SMMU bypass bank readback", "SMMU stream context readback", "SMMU stream mapping readback", "no free context bank", "bad window",
        "SMMU window bank readback", "SMMU window stream readback"};
    for (unsigned i = 0; i < sizeof names / sizeof *names; ++i) if (strcmp(e, names[i]) == 0) return static_cast<int32_t>(i) + 1;
    return 99;
}
uint64_t nowMs() {uint64_t ns; absolutetime_to_nanoseconds(mach_absolute_time(), &ns); return ns / 1000000;}
void fail(int step) {
    native_audio_stats[0] = -step;
    IOLog("QP_AUDIO fail=-%d status=%d ans=%d\n", step, native_audio_stats[1], native_audio_stats[2]);
}
void stage(int step) {
    native_audio_stats[0] = step;
    IOLog("QP_AUDIO stage=%d status=%d\n", step, native_audio_stats[1]);
}

struct Audio {
    Region gccLow, gcc17, gcc18, gcc1e, gcc23, gccVote, smmu, se[2];
    Region pins[16];
    unsigned pinCount;
    GeniI2c bus[2];
    uint16_t awId[AW_AMPS];
    uint16_t awSysCtrl[AW_AMPS];
    uint16_t awSysCtrl2[AW_AMPS];
    OSSharedPtr<IOBufferMemoryDescriptor> buffer;
    uint8_t *bufferVa;
    uint64_t bufferPa;
    Region low;
    uint64_t dspAddr;   // the buffer as the DSP takes it
    QcomAdspChannel *channel;
    IOLock *lock;
    IOSimpleLock *ringLock;
    struct RingSlot {uint32_t length; uint8_t data[kMessage];};
    RingSlot *ring;
    uint32_t ringHead, ringCount, token, handle;
    volatile uint32_t up;
    uint32_t mode;
    // The shared memory of the service (QcomAudioAbi.h).
    OSSharedPtr<IOBufferMemoryDescriptor> control, outRing, inRing;
    QcomAudioControl *ctl;
    int16_t *out;
    volatile uint32_t want;            // QcomAudioOutputRunning / QcomAudioInputRunning as the plug-in asks
    volatile uint32_t serving;         // the service accepts requests
    bool running, statusRead;
    uint64_t next, done, first;        // playback periods: next to send, returned so far, the first of this run (all absolute)
    uint64_t stopAsked;                // ms when the plug-in stopped output; the path stays up kKeepMs longer
    uint32_t inFlight;
    // Capture for the plug-in's input stream, once the microphone test passed: periods read from the DSP land in the capture ring at
    // capPos, which advances by the frames each one carries (both directions share one clock); syncCapture moves it when the DSP's clock
    // drifts from the host's.
    int16_t *in;
    bool micReady, capturing;
    uint32_t pendingReads[kCapSlots];
    bool readActive[kCapSlots];
    uint64_t capNext, capDone, capPos;   // capture periods asked and returned; the timeline frame the next captured sample goes to
    uint32_t capInFlight;
};
Audio gAudio;

// DSP thread: copy and wake, nothing else.
void dspState(void *, int up) {
    __atomic_store_n(&gAudio.up, up ? 1u : 0u, __ATOMIC_RELEASE);
    IOLockWakeup(gAudio.lock, &gAudio.ringCount, false);
}
void dspReceive(void *, const uint8_t *data, uint32_t length) {
    IOSimpleLockLock(gAudio.ringLock);
    if (gAudio.ringCount < kRing) {
        auto &slot = gAudio.ring[(gAudio.ringHead + gAudio.ringCount) % kRing];
        slot.length = length < kMessage ? length : kMessage;
        memcpy(slot.data, data, slot.length);
        gAudio.ringCount++;
    }
    IOSimpleLockUnlock(gAudio.ringLock);
    IOLockWakeup(gAudio.lock, &gAudio.ringCount, false);
}
// The next answer, waiting up to ms; false on timeout.
bool nextAnswer(ArAnswer &a, uint32_t ms) {
    const uint64_t end = nowMs() + ms;
    for (;;) {
        uint8_t data[kMessage];
        uint32_t length = 0;
        IOSimpleLockLock(gAudio.ringLock);
        if (gAudio.ringCount) {
            auto &slot = gAudio.ring[gAudio.ringHead];
            length = slot.length;
            memcpy(data, slot.data, length);
            gAudio.ringHead = (gAudio.ringHead + 1) % kRing;
            gAudio.ringCount--;
        }
        IOSimpleLockUnlock(gAudio.ringLock);
        if (length) {
            if (ar_parse(data, length, &a) == ArBad) continue;
            native_audio_stats[2] = native_audio_stats[2] + 1;
            native_audio_stats[12] = (int32_t)a.opcode;
            return true;
        }
        const uint64_t now = nowMs();
        if (now >= end) return false;
        uint64_t deadline;
        clock_interval_to_deadline((uint32_t)(end - now), kMillisecondScale, &deadline);
        IOLockLock(gAudio.lock);
        if (!gAudio.ringCount) IOLockSleepDeadline(gAudio.lock, &gAudio.ringCount, deadline, THREAD_UNINT);
        IOLockUnlock(gAudio.lock);
    }
}
bool send(const uint8_t *packet, uint32_t length) {return length && qcom_adsp_send(gAudio.channel, packet, length) == 0;}
// Sends an APM command and waits for its basic result (or, for the map, the handle).
// Buffer answers that arrive while a command waits for its result belong to the running streams: once the service runs they go to handle()
// ([audio-sync] passed=). Dropping them (until i537) left inFlight / capInFlight counting buffers the DSP had returned, so every graph
// command during playback or capture shrank the DSP's queue until the stream starved: the stutter of playback and recordings.
void handle(const ArAnswer &a);
bool command(uint32_t length, const uint8_t *packet, uint32_t opcode) {
    if (!send(packet, length)) return false;
    ArAnswer a;
    const uint64_t end = nowMs() + 2000;
    while (nowMs() < end) {
        if (!nextAnswer(a, 2000)) break;
        if (a.opcode == AR_OP_MEM_MAP_DONE && opcode == AR_OP_MEM_MAP) {gAudio.handle = a.handle; native_audio_stats[3] = (int32_t)a.handle; return true;}
        if (a.opcode == GPR_OP_BASIC_RESULT && a.result_opcode == opcode) {native_audio_stats[1] = (int32_t)a.status; return a.status == 0;}
        if ((a.opcode == AR_OP_PRM_REQUEST_DONE && opcode == AR_OP_PRM_REQUEST) || (a.opcode == AR_OP_PRM_RELEASE_DONE && opcode == AR_OP_PRM_RELEASE)) {
            native_mic_stats[1] = (int32_t)a.status;
            return a.status == 0;
        }
        if ((gAudio.serving || gAudio.running || gAudio.capturing) && (a.opcode == AR_OP_WRITE_DONE || a.opcode == AR_OP_READ_DONE)) {
            handle(a);
            native_audio_passed = native_audio_passed + 1;
        }
    }
    native_audio_stats[1] = -60;
    return false;
}

// One I2C transfer on bus b, waiting by polling (20 us steps, 20 ms per stage of the timeout ladder).
bool i2cWait(GeniI2c &g) {
    for (int stageLeft = 3; stageLeft > 0; ) {
        for (unsigned i = 0; i < 1000; ++i) {
            const int r = geni_i2c_poll(&g);
            if (r == GeniDone) return true;
            if (r == GeniFailed) {native_audio_stats[13] = native_audio_stats[13] + 1; return false;}
            IODelay(20);
        }
        const int r = geni_i2c_timeout(&g);
        if (r != GeniPending) break;
        --stageLeft;
    }
    native_audio_stats[13] = native_audio_stats[13] + 1;
    return false;
}
bool awRead(unsigned amp, uint8_t reg, uint16_t *val) {
    GeniI2c &g = gAudio.bus[0];
    g.address = aw882xx_addr(amp);
    if (!g.address || geni_i2c_start_read_bytes(&g, &reg, 1, 2)) return false;
    if (!i2cWait(g)) return false;
    if (val) *val = aw882xx_decode_read(g.rx);
    return true;
}
bool awWrite(unsigned amp, uint8_t reg, uint16_t val) {
    GeniI2c &g = gAudio.bus[0];
    uint8_t buf[3];
    g.address = aw882xx_addr(amp);
    const uint32_t n = aw882xx_encode_write(reg, val, buf);
    if (!g.address || geni_i2c_start_write_bytes(&g, buf, n)) return false;
    return i2cWait(g);
}
bool awUpdate(unsigned amp, uint8_t reg, uint16_t mask, uint16_t val) {
    uint16_t cur = 0;
    if (!awRead(amp, reg, &cur)) return false;
    return awWrite(amp, reg, (uint16_t)((cur & ~mask) | (val & mask)));
}

// The DSP's audio streams in pass-through (the bypass bank the storage and touch drivers share). Programming a translating context for
// them reset the board every time (i496 to i502, whatever bank or table): the hypervisor does not let the kernel translate them.
bool setupSmmu() {
    if (!mapRegion(kSmmu, QP_APPS_SMMU_SIZE, gAudio.smmu)) return false;
    struct smmu_io io = {reinterpret_cast<void *>(gAudio.smmu.va), smmuRd, smmuWr};
    AppsSmmuLock smmuGuard;
    if (!smmuGuard.ready()) return false;
    int32_t result = 0;
    for (unsigned i = 0; i < sizeof kStreams / sizeof *kStreams; ++i) {
        struct smmu_plan plan = smmu_plan_bypass(&io, kStreams[i], gAudio.bufferPa, kBufferBytes);
        const char *e = plan.error ? plan.error : smmu_configure_bypass(&io, &plan, kStreams[i]);
        if (!e) result |= 1 << i;
        else if (!(result >> 8)) result |= smmuErrorCode(e) << 8;
    }
    native_audio_stats[9] = result;
    return (result & 1) != 0;
}

// The board profile supplies a low 32-bit DSP buffer. Verify its reservation before enabling PCM.
bool setupBuffer() {
    uint64_t pa = kLowBuffer;
    if ((pa & 0xfff) || pa + kBufferBytes > 0x100000000ULL || !mapRegion(pa, kBufferBytes, gAudio.low, kIOMapWriteCombineCache)) return false;
    gAudio.bufferPa = pa;
    gAudio.dspAddr = pa | (uint64_t(kStreams[0] & 0xf) << 32);
    gAudio.bufferVa = reinterpret_cast<uint8_t *>(gAudio.low.va);
    native_audio_pa = gAudio.bufferPa;
    memset(gAudio.bufferVa, 0, kBufferBytes);
    return true;
}

constexpr unsigned kAmpInventory = 8;
bool setupPins(bool includeI2s = true) {
    auto pin = [](unsigned gpio) -> uintptr_t {
        if (gAudio.pinCount >= 16 || !mapRegion(kTlmm + qp_tlmm_ctl(gpio), 0x1000, gAudio.pins[gAudio.pinCount])) return 0;
        return gAudio.pins[gAudio.pinCount++].va;
    };
    if (includeI2s) for (unsigned g : kI2sPins) {uintptr_t p = pin(g); if (!p) return false; wr32(p, 0, 1u << 2 | 3u << 6);}
    // pinctrl-sm8650: gpio70/71 func 1 = i2chub0_se3, 2 mA, bias-pull-up.
    for (unsigned g : kI2cPins) {uintptr_t p = pin(g); if (!p) return false; wr32(p, 0, 1u << 2 | 0u << 6 | 3u);}
    return true;
}

bool setupClocks() {
    if (!mapRegion(kGcc, 0x1000, gAudio.gccLow) || !mapRegion(kGcc + 0x17000, 0x1000, gAudio.gcc17) ||
        !mapRegion(kGcc + 0x23000, 0x1000, gAudio.gcc23) || !mapRegion(kGcc + 0x52000, 0x1000, gAudio.gccVote)) return false;
    wr32(gAudio.gccVote.va, QP_GCC_GPLL0_ENABLE & 0xfff, rd32(gAudio.gccVote.va, QP_GCC_GPLL0_ENABLE & 0xfff) | 1u);
    for (unsigned i = 0; i < 10000 && !(rd32(gAudio.gccLow.va, QP_GCC_GPLL0_MODE) & (1u << 31)); ++i) IODelay(10);
    // Ensure gcc_qupv3_i2c_s3_clk_src runs on XO (19.2 MHz, CFG=0).
    const uintptr_t s3rcg = gAudio.gcc17.va + (kS3Rcg & 0xfff);
    if ((rd32(s3rcg, 4) & 0x3fffu) != 0) {
        wr32(s3rcg, 4, 0);
        wr32(s3rcg, 0, rd32(s3rcg, 0) | 1u);
        for (unsigned i = 0; i < 1000 && (rd32(s3rcg, 0) & 1u); ++i) IODelay(10);
    }
    wr32(gAudio.gccVote.va, kVote1 & 0xfff, rd32(gAudio.gccVote.va, kVote1 & 0xfff) | kVote1Bits);
    const uint32_t halts[3] = {0x23000, 0x23004, 0x17058};
    bool ok = false;
    for (unsigned i = 0; i < 2000 && !ok; ++i) {
        ok = true;
        for (uint32_t reg : halts) {
            const uintptr_t page = (reg >> 12) == 0x17 ? gAudio.gcc17.va : gAudio.gcc23.va;
            const uint32_t v = rd32(page, reg & 0xfff);
            if ((v & QP_CBCR_CLK_OFF) && !(v & 2u)) ok = false;
        }
        if (!ok) IODelay(10);
    }
    IOLog("QP_I2C_CLK ok=%d h0=%08x h1=%08x h2=%08x rcg=%08x/%08x\n",
          ok ? 1 : 0, rd32(gAudio.gcc23.va, 0x0), rd32(gAudio.gcc23.va, 0x4), rd32(gAudio.gcc17.va, 0x058),
          rd32(s3rcg, 0), rd32(s3rcg, 4));
    return ok;
}

// Brings one engine to I2C at 400 kHz if the boot loader left it unconfigured, then hands it to the transfer core.
bool setupBus(unsigned b) {
    if (!mapRegion(kSe[b], QP_SE_SIZE, gAudio.se[b])) return false;
    const uintptr_t se = gAudio.se[b].va;
    const uint32_t fw = rd32(se, GENI_FW_REVISION), clk = rd32(se, GENI_CLK_CFG),
                   scl = rd32(se, GENI_SCL_COUNTERS), ifdis = rd32(se, GENI_IF_DISABLE),
                   hw0 = rd32(se, GENI_HW_PARAM_0);
    const uint32_t proto = (fw >> 8) & 0xffu;
    IOLog("QP_I2C_HUB fw=%08x clk=%08x scl=%08x ifdis=%08x hw0=%08x\n", fw, clk, scl, ifdis, hw0);
    native_audio_stats[10 + b] = (int32_t)(proto << 24 | (clk & 0xffffff));
    if (proto != GENI_PROTO_I2C) return false;
    if (!(clk & 1u) || !scl) {
        wr32(se, 0x28, rd32(se, 0x28) | 0x7fu);             // clock gating controls on
        wr32(se, 0x24, 0x7fu);                              // default output control
        wr32(se, 0x20, 1u);                                 // force default
        wr32(se, GENI_CLK_CFG, kClkCfg);
        wr32(se, GENI_SCL_COUNTERS, kSclCounters);
    }
    const GeniIo io = {ioRd, ioWr, reinterpret_cast<void *>(se)};
    uint32_t config = 0;
    if (geni_i2c_prepare_hub(&gAudio.bus[b], &io, 0x34, &config)) return false;
    native_audio_stats[10 + b] = (int32_t)config;
    return true;
}

bool setupAmps() {
    int32_t found = 0;
    for (unsigned amp = 0; amp < AW_AMPS; ++amp) {
        const uint8_t addr = aw882xx_addr(amp);
        uint16_t id = 0, st = 0, sin = 0, sc = 0, sc2 = 0, i2s1 = 0, i2s2 = 0, i2s3 = 0, c4 = 0, vbat = 0, pvdd = 0, pll1 = 0;
        if (!awRead(amp, AW_REG_ID, &id)) {
            IOLog("QP_AW[%u]@0x%02x NACK\n", amp, addr);
            continue;
        }
        awRead(amp, AW_REG_SYSST, &st);
        awRead(amp, AW_REG_SYSINT, &sin);
        awRead(amp, AW_REG_SYSCTRL, &sc);
        awRead(amp, AW_REG_SYSCTRL2, &sc2);
        awRead(amp, AW_REG_I2SCTRL1, &i2s1);
        awRead(amp, AW_REG_I2SCTRL2, &i2s2);
        awRead(amp, AW_REG_I2SCTRL3, &i2s3);
        awRead(amp, AW_REG_HAGCCFG4, &c4);
        awRead(amp, AW_REG_VBAT, &vbat);
        awRead(amp, AW_REG_PVDD, &pvdd);
        awRead(amp, AW_REG_PLLCTRL1, &pll1);
        IOLog("QP_AW[%u]@0x%02x id=%04x st=%04x int=%04x sc=%04x sc2=%04x i2s=%04x/%04x/%04x c4=%04x v=%04x/%04x pll=%04x\n",
              amp, addr, id, st, sin, sc, sc2, i2s1, i2s2, i2s3, c4, vbat, pvdd, pll1);
        gAudio.awId[amp] = id;
        native_audio_amps[amp][0] = id;
        native_audio_amps[amp][1] = st;
        /* Keep muted/powered down and configure 48 kHz 16-bit 32fs I2S format + L/R channel selection. */
        const uint16_t scDown = aw882xx_sysctrl_power_down(sc, id);
        const uint16_t fmt1 = aw882xx_format_i2sctrl1(i2s1, aw882xx_is_right(amp));
        const uint16_t fmt2 = aw882xx_format_i2sctrl2(i2s2);
        awWrite(amp, AW_REG_SYSCTRL, scDown);
        awWrite(amp, AW_REG_I2SCTRL1, fmt1);
        awWrite(amp, AW_REG_I2SCTRL2, fmt2);
        if (id == AW_CHIP_ID_88261 || id == AW_CHIP_ID_88166)
            awUpdate(amp, AW_REG_PLLCTRL1, (uint16_t)(1u << 6), (uint16_t)(1u << 6)); /* 48 kHz CCO bypass */
        uint16_t clr = 0;
        awRead(amp, AW_REG_SYSINT, &clr);
        awRead(amp, AW_REG_SYSINT, &clr);
        gAudio.awSysCtrl[amp] = scDown;
        gAudio.awSysCtrl2[amp] = sc2;
        found |= 1 << amp;
    }
    native_audio_stats[6] = found;
    return found != 0;
}

void readAmpStatus() {
    int32_t locked = 0, errors = 0;
    for (unsigned amp = 0; amp < AW_AMPS; ++amp) {
        if (!(native_audio_stats[6] & (1 << amp))) continue;
        uint16_t st = 0, sin = 0, sc = 0, sc2 = 0, dac = 0, cap = 0, i2s1 = 0;
        if (!awRead(amp, AW_REG_SYSST, &st)) continue;
        awRead(amp, AW_REG_SYSINT, &sin);
        awRead(amp, AW_REG_SYSCTRL, &sc);
        awRead(amp, AW_REG_SYSCTRL2, &sc2);
        awRead(amp, 0x20u, &dac);
        awRead(amp, 0x27u, &cap);
        awRead(amp, AW_REG_I2SCTRL1, &i2s1);
        native_audio_amps[amp][2] = st;
        native_audio_amps[amp][3] = sin;
        if (aw882xx_pll_locked(st)) locked |= 1 << amp;
        if (aw882xx_has_errors(st)) errors |= 1 << amp;
        IOLog("QP_AW_ST[%u] st=%04x int=%04x sc=%04x sc2=%04x i2s1=%04x dac=%04x cap=%04x\n",
              amp, st, sin, sc, sc2, i2s1, dac, cap);
    }
    native_audio_stats[7] = locked;
    native_audio_stats[8] = errors;
}

void powerDownAmps() {
    for (unsigned amp = 0; amp < AW_AMPS; ++amp) {
        if (!(native_audio_stats[6] & (1 << amp))) continue;
        const uint16_t id = gAudio.awId[amp];
        const uint16_t muteVol = aw882xx_volume_reg(id, gAudio.awSysCtrl2[amp], AW_MUTE_VOL);
        awWrite(amp, AW_REG_SYSCTRL2, muteVol);
        const uint16_t down = aw882xx_sysctrl_power_down(gAudio.awSysCtrl[amp], id);
        awWrite(amp, AW_REG_SYSCTRL, down);
        gAudio.awSysCtrl[amp] = down;
    }
}

bool waitUp(uint32_t ms) {
    const uint64_t end = nowMs() + ms;
    while (!__atomic_load_n(&gAudio.up, __ATOMIC_ACQUIRE)) {
        if (nowMs() >= end) return false;
        IOSleep(10);
    }
    return true;
}

// Asks until the framework manager says ready (status 1), 100 ms apart, at most 100 times.
bool dspReady() {
    uint8_t b[GPR_MAX_PACKET];
    for (unsigned query = 0; query < 100; ++query) {
        const GprPacket q = {.dst_domain = GPR_DOMAIN_ADSP, .src_domain = GPR_DOMAIN_APPS, .src_port = kPort, .dst_port = GPR_PORT_APM,
                             .token = ++gAudio.token, .opcode = GPR_OP_APM_GET_SPF_STATE};
        if (send(b, gpr_encode(b, sizeof b, &q, nullptr, 0))) {
            const uint64_t end = nowMs() + 1000;
            ArAnswer a;
            while (nowMs() < end && nextAnswer(a, 1000)) {
                if (a.opcode == GPR_OP_APM_SPF_STATE) {native_audio_stats[1] = (int32_t)a.status; if (a.status == 1) return true; break;}
                if (a.opcode == GPR_OP_BASIC_RESULT && a.result_opcode == GPR_OP_APM_GET_SPF_STATE) {native_audio_stats[1] = (int32_t)a.status; break;}
            }
        }
        IOSleep(100);
    }
    fail(51);
    return false;
}

bool setupShared() {
    const IOOptionBits shared = static_cast<IOOptionBits>(kIODirectionInOut) | static_cast<IOOptionBits>(kIOMemoryKernelUserShared);
    gAudio.control = OSSharedPtr<IOBufferMemoryDescriptor>(IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, shared, 4096, 4096), OSNoRetain);
    gAudio.outRing = OSSharedPtr<IOBufferMemoryDescriptor>(IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, shared,
        kRingFrames * QCOM_AUDIO_OUT_CHANNELS * 2, 4096), OSNoRetain);
    gAudio.inRing = OSSharedPtr<IOBufferMemoryDescriptor>(IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, shared,
        kRingFrames * QCOM_AUDIO_IN_CHANNELS * 2, 4096), OSNoRetain);
    if (!gAudio.control || !gAudio.outRing || !gAudio.inRing) return false;
    gAudio.ctl = static_cast<QcomAudioControl *>(gAudio.control->getBytesNoCopy());
    gAudio.out = static_cast<int16_t *>(gAudio.outRing->getBytesNoCopy());
    gAudio.in = static_cast<int16_t *>(gAudio.inRing->getBytesNoCopy());
    memset(gAudio.ctl, 0, 4096);
    memset(gAudio.out, 0, kRingFrames * QCOM_AUDIO_OUT_CHANNELS * 2);
    memset(gAudio.inRing->getBytesNoCopy(), 0, kRingFrames * QCOM_AUDIO_IN_CHANNELS * 2);
    mach_timebase_info_data_t tb;
    clock_timebase_info(&tb);
    QcomAudioControl *c = gAudio.ctl;
    c->rate = kRate; c->out_channels = QCOM_AUDIO_OUT_CHANNELS; c->in_channels = QCOM_AUDIO_IN_CHANNELS;
    c->period_frames = kPeriodFrames; c->ring_frames = kRingFrames; c->lead_frames = kLeadFrames;
    c->ticks_per_frame_q32 = qp_ticks_q32(tb.numer, tb.denom, kRate);
    if (!c->ticks_per_frame_q32) return false;
    c->out_anchor_host = mach_absolute_time();
    c->in_anchor_host = c->out_anchor_host;
    c->version = QCOM_AUDIO_VERSION;
    __atomic_store_n(&c->magic, QCOM_AUDIO_MAGIC, __ATOMIC_RELEASE);
    return true;
}

// [audio-service] peak=: the largest sample magnitude the plug-in's playback (low half) and capture (high half) carried.
extern "C" volatile int32_t native_audio_service[8];
void notePeak(const int16_t *p, uint32_t count, unsigned shift) {
    int32_t peak = 0;
    for (uint32_t i = 0; i < count; ++i) {const int32_t v = p[i] < 0 ? -p[i] : p[i]; if (v > peak) peak = v;}
    if (peak > 0x7fff) peak = 0x7fff;
    const uint32_t now = (uint32_t)native_audio_service[7], mine = (now >> shift) & 0xffffu;
    if ((uint32_t)peak > mine) native_audio_service[7] = (int32_t)((now & ~(0xffffu << shift)) | (uint32_t)peak << shift);
}

// The frame of the shared timeline that plays now.
uint64_t framesNow() {
    const uint64_t now = mach_absolute_time(), anchor = gAudio.ctl->out_anchor_host;
    if (now <= anchor) return 0;
    uint64_t elapsed = 0;
    absolutetime_to_nanoseconds(now - anchor, &elapsed);
    return qp_elapsed_frames(elapsed, kRate);
}

// [audio-sync]: playback resyncs, the least and most drift of playback from its steady lead (frames), capture resyncs.
extern "C" {volatile int32_t native_audio_sync[5] = {0, 0x7fffffff, -0x7fffffff, 0, 0};}
// The DSP answers a buffer once it has copied it into its own queue, so the steady distance between the next period and the play position
// is whatever the run settles at (i534: 200 to 870 frames, not kInFlight periods). Each run takes it once the queue has filled; when the
// DSP's clock and the host's have drifted three periods from it, the next period is set back to it (one click).
constexpr int64_t kDriftLimit = 3 * kPeriodFrames;
int64_t gBaseLead, gBaseCapture;
void syncPlayback() {
    const uint64_t now = framesNow(), played = gAudio.done - gAudio.first;
    const int64_t lead = (int64_t)(gAudio.next * kPeriodFrames) - (int64_t)now;
    if (played < 2 * kInFlight) return;
    if (played == 2 * kInFlight) {
        // The DSP takes buffers into a queue of its own before it answers, so a period is taken about gBaseLead before it plays. The
        // audio server must have written it by then: the published lead (the plug-in's latency and safety offset follow it) is that
        // plus two periods (i537: with a fixed 3360-frame safety offset 2233 periods were taken before they were written).
        gBaseLead = lead;
        native_audio_sync[4] = (int32_t)lead;
        const int64_t want = lead + 2 * (int64_t)kPeriodFrames;
        gAudio.ctl->lead_frames = (uint32_t)(want < (int64_t)kLeadFrames ? kLeadFrames : want > 24000 ? 24000 : want);
        return;
    }
    const int64_t drift = lead - gBaseLead;
    if (drift < native_audio_sync[1]) native_audio_sync[1] = (int32_t)drift;
    if (drift > native_audio_sync[2]) native_audio_sync[2] = (int32_t)drift;
    if (drift > kDriftLimit || drift < -kDriftLimit) {
        gAudio.next = (uint64_t)((int64_t)now + gBaseLead + kPeriodFrames / 2) / kPeriodFrames;
        native_audio_sync[0] = native_audio_sync[0] + 1;
    }
}
// The same for capture: the distance between the capture position and the play position settles once per run; capPos follows when it
// drifts three periods from that.
void syncCapture() {
    const int64_t gap = (int64_t)framesNow() - (int64_t)gAudio.capPos;
    if (gAudio.capDone < 2 * kInFlight) return;
    if (gAudio.capDone == 2 * kInFlight) {gBaseCapture = gap; return;}
    if (gap - gBaseCapture > kDriftLimit || gBaseCapture - gap > kDriftLimit) {
        gAudio.capPos = (uint64_t)((int64_t)gAudio.capPos + gap - gBaseCapture);
        native_audio_sync[3] = native_audio_sync[3] + 1;
    }
}

// Sends period n (timeline frames n * kPeriodFrames on) from the playback ring through DSP slot n % kSlots. The ring is not a multiple
// of the period, so a period can wrap; the frames taken are cleared, so a frame the plug-in did not write in time
// plays as silence instead of what the ring held one turn earlier (i531: periods past the ring's end read beyond it).
bool submit(uint64_t n) {
    uint8_t b[GPR_MAX_PACKET];
    const uint32_t slot = (uint32_t)(n % kSlots);
    int16_t *dst = reinterpret_cast<int16_t *>(gAudio.bufferVa + slot * kPeriodBytes);
    const uint32_t at = (uint32_t)((n * kPeriodFrames) % kRingFrames), head = kRingFrames - at < kPeriodFrames ? kRingFrames - at : kPeriodFrames;
    memcpy(dst, gAudio.out + at * kChannels, head * kChannels * 2);
    if (head < kPeriodFrames) memcpy(dst + head * kChannels, gAudio.out, (kPeriodFrames - head) * kChannels * 2);
    {
        memset(gAudio.out + at * kChannels, 0, head * kChannels * 2);
        if (head < kPeriodFrames) memset(gAudio.out, 0, (kPeriodFrames - head) * kChannels * 2);
        // Late: the audio server is running and had not written the period yet (the five seconds kept after a stop do not count).
        uint64_t recent = 0;
        nanoseconds_to_absolutetime(100000000ULL, &recent);
        if ((gAudio.want & QcomAudioOutputRunning) && mach_absolute_time() - gAudio.ctl->out_written_host < recent &&
            gAudio.ctl->out_written < (n + 1) * kPeriodFrames) {
            gAudio.ctl->out_late = gAudio.ctl->out_late + 1;
        }
        // A hole: a period the plug-in had written past that still holds 64 silent frames in a row while sound was playing.
        else if ((gAudio.want & QcomAudioOutputRunning) && gAudio.ctl->out_written >= (n + 1) * kPeriodFrames) {
            uint32_t run = 0, longest = 0, loud = 0;
            for (uint32_t i = 0; i < kPeriodFrames; ++i) {
                const bool quiet = dst[2 * i] == 0 && dst[2 * i + 1] == 0;
                run = quiet ? run + 1 : 0;
                if (run > longest) longest = run;
                if (!quiet) loud++;
            }
            if (longest >= 64 && loud) gAudio.ctl->out_holes = gAudio.ctl->out_holes + 1;
        }
        notePeak(dst, kPeriodFrames * kChannels, 0);
    }
    cacheClean(dst, kPeriodBytes);
    if (!send(b, ar_write(b, sizeof b, kPort, (uint32_t)n, gAudio.dspAddr + slot * kPeriodBytes, gAudio.handle, kPeriodBytes))) return false;
    native_audio_stats[4] = native_audio_stats[4] + 1;
    gAudio.inFlight++;
    return true;
}

bool graphs(uint32_t opcode) {
    uint8_t b[GPR_MAX_PACKET];
    const uint32_t first = opcode == AR_OP_GRAPH_STOP ? AR_SG_PLAY : AR_SG_SPEAKER, second = first == AR_SG_PLAY ? AR_SG_SPEAKER : AR_SG_PLAY;
    const bool a = command(ar_graph_command(b, sizeof b, kPort, ++gAudio.token, opcode, first), b, opcode);
    const bool c = command(ar_graph_command(b, sizeof b, kPort, ++gAudio.token, opcode, second), b, opcode);
    return a && c;
}

void powerUpAmps() {
    int32_t locked = 0, errors = 0;
    for (unsigned amp = 0; amp < AW_AMPS; ++amp) {
        if (!(native_audio_stats[6] & (1 << amp))) continue;
        const uint16_t id = gAudio.awId[amp];
        uint16_t sc = gAudio.awSysCtrl[amp];
        awRead(amp, AW_REG_SYSCTRL, &sc);
        /* Step 1: exit PWDN while keeping AMPPD=1 & HMUTE=1 so PLL locks onto active I2S BCLK/WS (try 32fs, then 64fs). */
        uint16_t scMid = (uint16_t)((sc & ~AW_SYSCTRL_PWDN) | AW_SYSCTRL_AMPPD | AW_SYSCTRL_HMUTE);
        awWrite(amp, AW_REG_SYSCTRL, scMid);
        IOSleep(2);
        uint16_t st = 0;
        unsigned bckFs = 32;
        for (unsigned poll = 0; poll < 5; ++poll) {
            if (awRead(amp, AW_REG_SYSST, &st) && aw882xx_pll_locked(st)) break;
            IOSleep(2);
        }
        if (!aw882xx_pll_locked(st)) {
            bckFs = 64;
            awUpdate(amp, AW_REG_I2SCTRL1, (uint16_t)(3u << 4), (uint16_t)(2u << 4)); /* I2SBCK=64fs */
            for (unsigned poll = 0; poll < 5; ++poll) {
                if (awRead(amp, AW_REG_SYSST, &st) && aw882xx_pll_locked(st)) break;
                IOSleep(2);
            }
        }
        /* Step 2: exit AMPPD, set -6 dB headroom volume, then unmute and clear stale interrupts. */
        scMid = aw882xx_sysctrl_power_on(sc, id, 0);
        awWrite(amp, AW_REG_SYSCTRL, scMid);
        IOSleep(2);
        const uint16_t volReg = aw882xx_volume_reg(id, gAudio.awSysCtrl2[amp], 48u);
        awWrite(amp, AW_REG_SYSCTRL2, volReg);
        const uint16_t scOn = aw882xx_sysctrl_power_on(sc, id, 1);
        awWrite(amp, AW_REG_SYSCTRL, scOn);
        uint16_t sin = 0, scNow = 0, sc2Now = 0;
        awRead(amp, AW_REG_SYSINT, &sin);
        awRead(amp, AW_REG_SYSINT, &sin);
        awRead(amp, AW_REG_SYSST, &st);
        awRead(amp, AW_REG_SYSCTRL, &scNow);
        awRead(amp, AW_REG_SYSCTRL2, &sc2Now);
        gAudio.awSysCtrl[amp] = scNow;
        gAudio.awSysCtrl2[amp] = sc2Now;
        native_audio_amps[amp][2] = st;
        native_audio_amps[amp][3] = sin;
        if (aw882xx_pll_locked(st)) locked |= 1 << amp;
        if (aw882xx_has_errors(st)) errors |= 1 << amp;
        IOLog("QP_AW_UP[%u] bck=%ufs st=%04x int=%04x sc=%04x sc2=%04x\n", amp, bckFs, st, sin, scNow, sc2Now);
    }
    native_audio_stats[7] = locked;
    native_audio_stats[8] = errors;
}

void logAudioDiag(const char *tag) {
    const QcomAudioDiag *d = gAudio.ctl ? reinterpret_cast<const QcomAudioDiag *>(reinterpret_cast<const uint8_t *>(gAudio.ctl) + QCOM_AUDIO_DIAG_OFFSET) : nullptr;
    IOLog("QP_AUDIO_DIAG tag=%s open=%d req=%d ref=%d maps=%d peak=0x%x out_f=%llu in_f=%llu late=%u holes=%u loads=%u unk=%u vol=%u/%u mix=%u wr=%u inmiss=%u clk=%u/%d resync=%d in_late=%u\n",
          tag, native_audio_service[1], native_audio_service[3], native_audio_service[4],
          native_audio_service[5], (unsigned)native_audio_service[7],
          gAudio.ctl ? (unsigned long long)gAudio.ctl->out_frames : 0ULL,
          gAudio.ctl ? (unsigned long long)gAudio.ctl->in_frames : 0ULL,
          gAudio.ctl ? gAudio.ctl->out_late : 0u,
          gAudio.ctl ? gAudio.ctl->out_holes : 0u,
          d ? d->loads : 0u, d ? d->count : 0u,
          d ? d->volume_milli : 0u, d ? d->volume_sets : 0u,
          d ? d->mix_peak : 0u, d ? d->writes : 0u,
          d ? d->in_misses : 0u,
          d ? d->host_clock : 0u, d ? d->host_clock_result : -99,
          native_audio_sync[0],
          gAudio.ctl ? gAudio.ctl->in_late : 0u);
    if (d && (d->writes > 0 || (gAudio.ctl && gAudio.ctl->in_frames > 0))) {
        IOLog("QP_AUDIO_IO tag=%s writes=%u ahead=%d..%d behind=%d..%d gaps=%u/%u overlaps=%u/%u skew=%d..%d\n",
              tag, d->writes, d->ahead_min, d->ahead_max, d->behind_min, d->behind_max,
              d->gaps, d->gap_frames, d->overlaps, d->overlap_max, d->skew_min, d->skew_max);
    }
    if (d && d->count) {
        char buf[256];
        int n = snprintf(buf, sizeof buf, "QP_AUDIO_UNK tag=%s n=%u", tag, d->count);
        for (unsigned i = 0; i < d->count && i < QCOM_AUDIO_DIAG_SLOTS && n > 0 && n < (int)sizeof buf - 16; ++i) {
            const uint32_t s = d->selector[i], w = d->where[i];
            n += snprintf(buf + n, sizeof buf - (size_t)n, " %c%c%c%c@%u%c",
                          (char)(s >> 24), (char)(s >> 16), (char)(s >> 8), (char)s, w >> 24, (char)(w & 0xff));
        }
        IOLog("%s\n", buf);
    }
    if (gAudio.ctl) {
        const QcomAudioTrace *tr = reinterpret_cast<const QcomAudioTrace *>(reinterpret_cast<const uint8_t *>(gAudio.ctl) + QCOM_AUDIO_TRACE_OFFSET);
        const unsigned total = tr->count < QCOM_AUDIO_TRACE_SLOTS ? tr->count : QCOM_AUDIO_TRACE_SLOTS;
        for (unsigned first = 0; first < total; first += 16) {
            char buf[256];
            int n = snprintf(buf, sizeof buf, "QP_AUDIO_TRACE tag=%s %u/%u", tag, first, total);
            for (unsigned i = first; i < total && i < first + 16 && n > 0 && n < (int)sizeof buf - 14; ++i) {
                const uint32_t s = tr->entry[i][0], w = tr->entry[i][1];
                if (w & 8) {
                    n += snprintf(buf + n, sizeof buf - (size_t)n, " throw@%x", s);
                    continue;
                }
                const char kind = (char)((w & 4) ? 'V' : (w & 1) ? ((w & 2) ? 'S' : 's') : ((w & 2) ? 'G' : 'g'));
                n += snprintf(buf + n, sizeof buf - (size_t)n, " %c%c%c%c%u%c%c",
                              (char)(s >> 24), (char)(s >> 16), (char)(s >> 8), (char)s, w >> 24, (char)((w >> 16) & 0xff), kind);
            }
            IOLog("%s\n", buf);
        }
    }
}

void startOutput() {
    if (gAudio.running) return;
    if (!graphs(AR_OP_GRAPH_PREPARE) || !graphs(AR_OP_GRAPH_START)) {
        return;
    }
    // The DSP plays the first period at once, so it is the period of the timeline that plays now; the ones queued behind it follow in
    // order. (i533 labelled it kLeadFrames later, so every period was taken before the audio server wrote it: gaps, stutter and pops.)
    QcomAudioControl *c = gAudio.ctl;
    // The plug-in adds each IO context's mix to the ring, so frames left from the last run must not be in it.
    memset(gAudio.out, 0, kRingFrames * kChannels * 2);
    gAudio.next = gAudio.done = gAudio.first = (framesNow() + kPeriodFrames - 1) / kPeriodFrames;
    c->out_frames = 0;
    gAudio.inFlight = 0;
    gAudio.statusRead = false;
    gAudio.running = true;
    while (gAudio.inFlight < kInFlight && submit(gAudio.next)) gAudio.next++;
    /* Wait briefly for ADSP to start driving Primary I2S BCLK/WS before releasing AW882xx PLL/amp power-down. */
    IOSleep(10);
    powerUpAmps();
    __atomic_or_fetch(&c->state, QcomAudioOutputRunning, __ATOMIC_ACQ_REL);
    native_audio_stats[14] = native_audio_stats[14] + 1;
    IOLog("QP_AUDIO_OUT start\n");
}

void stopOutput() {
    if (!gAudio.running) return;
    gAudio.running = false;
    powerDownAmps();
    graphs(AR_OP_GRAPH_STOP);
    __atomic_and_fetch(&gAudio.ctl->state, ~uint32_t(QcomAudioOutputRunning), __ATOMIC_ACQ_REL);
    native_audio_stats[14] = native_audio_stats[14] + (1 << 16);
    {
        IOLog("QP_AUDIO_OUT stop\n");
        logAudioDiag("stop");
    }
}

extern "C" {extern volatile int32_t native_mic_capture[8];}
// Asks the DSP to fill capture period n.
bool askCapture(uint64_t n) {
    uint8_t b[GPR_MAX_PACKET];
    const uint32_t slot = (uint32_t)(n % kCapSlots);
    if (gAudio.readActive[slot]) return false;
    if (!send(b, ar_read(b, sizeof b, kPort, (uint32_t)n, gAudio.dspAddr + kCapOffset + slot * kCapBytes, gAudio.handle, kCapBytes))) return false;
    gAudio.pendingReads[slot] = (uint32_t)n;
    gAudio.readActive[slot] = true;
    gAudio.capInFlight++;
    return true;
}

void startInput() {
    if (gAudio.capturing || !gAudio.micReady) return;
    uint8_t b[GPR_MAX_PACKET];
    int prepSt[2] = {-99, -99}, startSt[2] = {-99, -99};
    for (unsigned i = 0; i < 2; ++i) {
        command(ar_graph_command(b, sizeof b, kPort, ++gAudio.token, AR_OP_GRAPH_PREPARE, kMicUp[i]), b, AR_OP_GRAPH_PREPARE);
        prepSt[i] = native_audio_stats[1];
    }
    bool started = true;
    for (unsigned i = 0; i < 2; ++i) {
        const bool ok = command(ar_graph_command(b, sizeof b, kPort, ++gAudio.token, AR_OP_GRAPH_START, kMicUp[i]), b, AR_OP_GRAPH_START);
        startSt[i] = native_audio_stats[1];
        if (!ok) {started = false; break;}
    }
    IOLog("QP_AUDIO_IN start ok=%d prep=%d/%d st=%d/%d\n", started ? 1 : 0, prepSt[0], prepSt[1], startSt[0], startSt[1]);
    if (!started) return;
    QcomAudioControl *c = gAudio.ctl;
    gAudio.capPos = framesNow();
    c->in_written = gAudio.capPos;
    c->in_frames = 0;
    memset(gAudio.in, 0, kRingFrames * 2);
    // Preserve request tokens across sessions so late completions cannot replay old input.
    memset(gAudio.readActive, 0, sizeof gAudio.readActive);
    gAudio.capDone = 0;
    gAudio.capInFlight = 0;
    gAudio.capturing = true;
    while (gAudio.capInFlight < kInFlight && askCapture(gAudio.capNext)) gAudio.capNext++;
    __atomic_or_fetch(&c->state, QcomAudioInputRunning, __ATOMIC_ACQ_REL);
    native_audio_stats[14] = native_audio_stats[14] + (1 << 8);
}

void stopInput() {
    if (!gAudio.capturing) return;
    gAudio.capturing = false;
    IOLog("QP_AUDIO_IN stop in_f=%llu in_late=%u done=%llu\n",
          (unsigned long long)gAudio.ctl->in_frames, gAudio.ctl->in_late, (unsigned long long)gAudio.capDone);
    uint8_t b[GPR_MAX_PACKET];
    for (uint32_t sg : kMicDown) command(ar_graph_command(b, sizeof b, kPort, ++gAudio.token, AR_OP_GRAPH_STOP, sg), b, AR_OP_GRAPH_STOP);
    __atomic_and_fetch(&gAudio.ctl->state, ~uint32_t(QcomAudioInputRunning), __ATOMIC_ACQ_REL);
    memset(gAudio.in, 0, kRingFrames * sizeof(*gAudio.in));
    gAudio.ctl->in_written = 0;
    native_audio_stats[14] = native_audio_stats[14] + (1 << 24);
}

// A returned capture buffer goes to the capture ring at the capture position. The DSP fills a buffer with whole frames of its own and may
// return fewer bytes than asked, from an offset into the buffer (i514: 956.6 bytes on average for 960); only those samples are taken, and
// the position advances by them. Copying whole periods put a few stale samples into every short one: the clicks of the recordings.
void captured(const ArAnswer &a) {
    static bool loggedRx = false, loggedErr = false;
    if (!loggedRx) {
        loggedRx = true;
        IOLog("QP_AUDIO_IN rx tok=%u st=%u h=%x/%x addr=%llx/%llx bytes=%u off=%u\n",
              a.token, a.status, a.handle, gAudio.handle,
              (unsigned long long)a.address, (unsigned long long)(gAudio.dspAddr + kCapOffset),
              a.data_bytes, a.offset);
    }
    if (!gAudio.capturing) return;
    const uint32_t tokSlot = a.token % kCapSlots;
    const uint32_t slot = (gAudio.readActive[tokSlot] && gAudio.pendingReads[tokSlot] == a.token)
        ? tokSlot
        : (uint32_t)((a.address - (gAudio.dspAddr + kCapOffset)) / kCapBytes) % kCapSlots;
    if (gAudio.readActive[slot]) {
        gAudio.readActive[slot] = false;
        if (gAudio.capInFlight) gAudio.capInFlight--;
    }
    const uint32_t offset = a.offset < kCapBytes ? (a.offset & ~1u) : 0u;
    const uint32_t bytes = a.data_bytes < kCapBytes - offset ? a.data_bytes : kCapBytes - offset;
    if (a.status != 0 || bytes == 0) {
        if (a.status != 0 && !loggedErr) {
            loggedErr = true;
            IOLog("QP_AUDIO_IN err st=%u bytes=%u off=%u\n", a.status, a.data_bytes, a.offset);
        }
        gAudio.ctl->in_late = gAudio.ctl->in_late + 1;
        while (gAudio.capInFlight < kInFlight && askCapture(gAudio.capNext)) gAudio.capNext++;
        return;
    }
    const int16_t *src = reinterpret_cast<const int16_t *>(gAudio.bufferVa + kCapOffset + slot * kCapBytes + offset);
    const uint32_t count = bytes / 2;
    syncCapture();
    const uint64_t t = gAudio.capPos;
    for (uint32_t i = 0; i < count; ++i) gAudio.in[(t + i) % kRingFrames] = src[i];
    if (count) notePeak(src, count, 16);
    gAudio.capPos = t + count;
    gAudio.ctl->in_written = gAudio.capPos;
    if (count < kPeriodFrames) native_audio_sync[3] = native_audio_sync[3] + (1 << 16);
    gAudio.capDone++;
    gAudio.ctl->in_frames = gAudio.ctl->in_frames + count;
    native_mic_capture[3] = native_mic_capture[3] + 1;
    if (gAudio.capturing) while (gAudio.capInFlight < kInFlight && askCapture(gAudio.capNext)) gAudio.capNext++;
}

void handle(const ArAnswer &a) {
    if (a.opcode == AR_OP_WRITE_DONE) {
        native_audio_stats[5] = native_audio_stats[5] + 1;
        if (a.status) native_audio_stats[1] = (int32_t)a.status;
        if (gAudio.inFlight) gAudio.inFlight--;
        gAudio.done++;
        gAudio.ctl->out_frames = (gAudio.done - gAudio.first) * kPeriodFrames;
        if (gAudio.running) {
            syncPlayback();
            while (gAudio.inFlight < kInFlight && submit(gAudio.next)) gAudio.next++;
        }
        if (gAudio.running && !gAudio.statusRead && gAudio.done - gAudio.first == 10) {readAmpStatus(); gAudio.statusRead = true;}
    } else if (a.opcode == AR_OP_READ_DONE) {
        captured(a);
    } else if (a.opcode == GPR_OP_BASIC_RESULT && a.status) {
        native_audio_stats[1] = (int32_t)a.status;
    }
}

void serve() {
    // A player can keep the device open after the recorder has stopped.
    uint64_t inputTimeout;
    nanoseconds_to_absolutetime(250000000ULL, &inputTimeout);
    uint64_t openedAt = 0, lastDiagAt = 0;
    uint32_t lastUnk = 0, lastTrace = 0;
    for (;;) {
        const uint32_t want = __atomic_load_n(&gAudio.want, __ATOMIC_ACQUIRE);
        {
            // The path stays up kKeepMs after the plug-in stops: the amplifiers' power-up would cut the start of the next sound.
            if (want & QcomAudioOutputRunning) {gAudio.stopAsked = 0; if (!gAudio.running) startOutput();}
            else if (gAudio.running && !gAudio.stopAsked) gAudio.stopAsked = nowMs();
            else if (gAudio.running && nowMs() - gAudio.stopAsked >= kKeepMs) {gAudio.stopAsked = 0; stopOutput();}
            const auto lastRead = __atomic_load_n(&gAudio.ctl->in_read_host, __ATOMIC_ACQUIRE);
            const bool input = qcom_input_requested(want, lastRead, mach_absolute_time(), inputTimeout);
            if (input && !gAudio.capturing) startInput();
            if (!input && gAudio.capturing) stopInput();
            if (native_audio_service[1] > 0 && gAudio.ctl) {
                const uint64_t now = nowMs();
                if (!openedAt) openedAt = now;
                const QcomAudioDiag *d = reinterpret_cast<const QcomAudioDiag *>(reinterpret_cast<const uint8_t *>(gAudio.ctl) + QCOM_AUDIO_DIAG_OFFSET);
                const QcomAudioTrace *tr = reinterpret_cast<const QcomAudioTrace *>(reinterpret_cast<const uint8_t *>(gAudio.ctl) + QCOM_AUDIO_TRACE_OFFSET);
                if ((!lastDiagAt && now - openedAt >= 8000) ||
                    (lastDiagAt && now - lastDiagAt >= 15000 && (d->count != lastUnk || tr->count != lastTrace))) {
                    lastDiagAt = now;
                    lastUnk = d->count;
                    lastTrace = tr->count;
                    logAudioDiag("poll");
                }
            }
        }
        ArAnswer a;
        if (nextAnswer(a, gAudio.running || gAudio.capturing ? 100 : 1000)) handle(a);
    }
}

bool openGraphs() {
    uint8_t b[GPR_MAX_PACKET];
    const ArFormat f = {kRate, 16, kChannels};
    if (!command(ar_open_speaker_device(b, sizeof b, kPort, ++gAudio.token), b, AR_OP_GRAPH_OPEN)) {fail(54); return false;}
    if (!command(ar_config_speaker_device(b, sizeof b, kPort, ++gAudio.token, &f), b, AR_OP_SET_CFG)) {fail(55); return false;}
    if (!command(ar_open_playback_stream(b, sizeof b, kPort, ++gAudio.token), b, AR_OP_GRAPH_OPEN)) {fail(56); return false;}
    if (!command(ar_config_playback_stream(b, sizeof b, kPort, ++gAudio.token, &f), b, AR_OP_SET_CFG)) {fail(57); return false;}
    if (!command(ar_config_playback_shmem(b, sizeof b, kPort, ++gAudio.token, &f), b, AR_OP_SET_CFG)) {fail(58); return false;}
    if (!command(ar_map(b, sizeof b, kPort, ++gAudio.token, gAudio.dspAddr, kBufferBytes), b, AR_OP_MEM_MAP)) {fail(53); return false;}
    return true;
}

// ---- the microphones (audio bit 2) ----
// The codec (WCD938x / WCD939x) sits on the TX SoundWire master of the low power audio subsystem. Every LPASS register below (pins, VA and TX
// macros, SoundWire) is unclocked until the DSP's PRM grants the macro and digital codec votes: they are touched only after those succeed.
constexpr uint64_t kLpassTlmm = 0x06e80000ULL, kTxMacro = 0x06ae0000ULL, kVaMacro = 0x06d44000ULL,
    kSwrTx = 0x06d30000ULL;
constexpr unsigned kWcdResetPin = 107;
void micStage(int s) {native_mic_stats[0] = s;}
void micFail(int s) {
    native_mic_stats[0] = -s;
    IOLog("QP_MIC fail=-%d prm=0x%x ver=0x%x link=0x%x slaves=0x%x irq=0x%x\n",
          s, (unsigned)native_mic_stats[1], (unsigned)native_mic_stats[3],
          (unsigned)native_mic_stats[4], (unsigned)native_mic_stats[5], (unsigned)native_mic_stats[12]);
}

// The codec's 1.8 V rail (vreg_l15b_1p8) through active TCS 2 of the apps RSC (0: the WiFi bring-up, 1: the DSP's proxy votes).
bool micRail() {
    // Platform manages RSC DRV2 exclusively through Nt01RpmhController; never touch raw 0x17a20000 TCS registers.
    IOLog("QP_MIC rail=uefi_assume\n");
    return true;
}

// The PRM commands go out from the PRM's own port, as its client sends them (i504: from our port the first vote was refused with status 1).
// [1] the three results: status of the macro vote | digital codec vote << 8 | clock request << 16 (0xff: no answer).
bool micPrm() {
    uint8_t b[GPR_MAX_PACKET];
    uint32_t statuses = 0;
    auto run = [&](uint32_t n) {
        native_mic_stats[1] = -1;
        const bool done = command(n, b, AR_OP_PRM_REQUEST);
        return done ? 0u : native_mic_stats[1] == -1 ? 0xffu : ((uint32_t)native_mic_stats[1] & 0xffu ? (uint32_t)native_mic_stats[1] & 0xffu : 0xfeu);
    };
    statuses |= run(ar_prm_vote(b, sizeof b, AR_PRM_IID, ++gAudio.token, AR_HW_MACRO, 1));
    statuses |= run(ar_prm_vote(b, sizeof b, AR_PRM_IID, ++gAudio.token, AR_HW_DCODEC, 1)) << 8;
    // The TX core clock: 19.2 MHz "couple no" as the macro drivers ask, else 9.6 MHz, else attribute 0 (i505 refused the first with 1).
    // [1] bits 31:24 say which one the DSP took (1 to 3, 0 none).
    static const struct {uint32_t hz, attribute;} clocks[] = {{19200000, 1}, {9600000, 1}, {19200000, 0}};
    uint32_t taken = 0, clock = 0;
    for (unsigned i = 0; i < 3 && !taken; ++i) {
        clock = run(ar_prm_clock_attr(b, sizeof b, AR_PRM_IID, ++gAudio.token, AR_CLK_TX_CORE_MCLK, clocks[i].hz, clocks[i].attribute));
        if (!clock) taken = i + 1;
    }
    statuses |= clock << 16 | taken << 24;
    native_mic_stats[1] = (int32_t)statuses;
    return (statuses & 0xffffu) == 0;   // register access needs the two votes; the clock only drives the bus
}

// SoundWire command FIFO of the TX master (v2.0 layout).
struct Swr {Region r; uint8_t id;};
Swr gSwr;
uint32_t swrPack(uint8_t data, uint8_t dev, uint8_t id, uint16_t reg) {return reg | (uint32_t)id << 16 | (uint32_t)dev << 20 | (uint32_t)data << 24;}
uint8_t nextId() {gSwr.id = gSwr.id < 14 ? gSwr.id + 1 : 0; return gSwr.id;}
bool swrWrite(uint8_t dev, uint16_t reg, uint8_t value) {
    for (unsigned i = 0; i < 100 && ((rd32(gSwr.r.va, 0x5050) >> 8) & 0x1f) >= 8; ++i) IODelay(50);
    wr32(gSwr.r.va, 0x5020, swrPack(value, dev, nextId(), reg));
    return true;
}
bool swrRead(uint8_t dev, uint16_t reg, uint8_t *value) {
    const uint8_t id = nextId();
    wr32(gSwr.r.va, 0x5024, swrPack(1, dev, id, reg));
    for (unsigned i = 0; i < 200; ++i) {
        if ((rd32(gSwr.r.va, 0x5050) >> 16) & 0x1f) {
            const uint32_t v = rd32(gSwr.r.va, 0x5040);
            if (((v >> 8) & 0xf) == id) {*value = (uint8_t)v; return true;}
            wr32(gSwr.r.va, 0x308, 1);   // flush and give up on a stale answer
            break;
        }
        IODelay(50);
    }
    native_mic_stats[14] = native_mic_stats[14] + 1;
    return false;
}

// The capture stream of one microphone (the board's "Mic1" route: AMIC3 on micbias 3 into ADC2, slave data port 1 channel 2, master
// port 2, TX decimator 0 from SWR_MIC1, codec DMA TX3) for audio bit 2, run for about two seconds: [0] stage (positive progress,
// negative the failing step), [1] last DSP status, [2] periods asked, [3] periods returned, [4] bytes, [5] peak, [6] mean absolute value,
// [7] non-zero samples
extern "C" {volatile int32_t native_mic_capture[8];}
bool swrUpdate(uint8_t dev, uint16_t reg, uint8_t mask, uint8_t value) {
    uint8_t v = 0;
    if (!swrRead(dev, reg, &v)) return false;
    return swrWrite(dev, reg, (uint8_t)((v & ~mask) | (value & mask)));
}
void capStage(int s) {native_mic_capture[0] = s;}
bool micStream(uint8_t dev, uintptr_t tx, uintptr_t m) {
    capStage(1);
    // Codec start (the codec driver's io_init), with the hardware's 1 ms and 10 ms waits.
    bool ok = swrUpdate(dev, 0x3103, 0x0e, 0x0e) && swrUpdate(dev, 0x3103, 0x80, 0x80);
    IOSleep(1);
    ok = ok && swrUpdate(dev, 0x3103, 0x40, 0x40);
    IOSleep(1);
    ok = ok && swrUpdate(dev, 0x3029, 0xf0, 0x80) && swrUpdate(dev, 0x3001, 0x80, 0x80) &&
         swrUpdate(dev, 0x3001, 0x40, 0x40);
    IOSleep(10);
    ok = ok && swrUpdate(dev, 0x3001, 0x40, 0) && swrUpdate(dev, 0x345b, 0x02, 0x02) && swrUpdate(dev, 0x31e1, 0xff, 0x14) &&
         swrUpdate(dev, 0x31df, 0x1f, 0x08);
    static const uint8_t fb[5] = {0x55, 0x44, 0x11, 0, 0};
    for (unsigned i = 0; i < 5 && ok; ++i) ok = swrWrite(dev, (uint16_t)(0x34d0 + i), fb[i]);
    for (uint16_t r : (const uint16_t[]){0x306b, 0x306e, 0x3071, 0x3074}) ok = ok && swrUpdate(dev, r, 0xe0, 0xe0);
    ok = ok && swrUpdate(dev, 0x308f, 0x01, 0);
    if (!ok) {
        capStage(-1);
        IOLog("QP_MIC_CAP st=%d dsp=%d asked=%d back=%d bytes=%d peak=%d mean=%d nz=%d\n",
              native_mic_capture[0], native_mic_capture[1], native_mic_capture[2], native_mic_capture[3],
              native_mic_capture[4], native_mic_capture[5], native_mic_capture[6], native_mic_capture[7]);
        return false;
    }
    capStage(2);
    // WCD939x: Micbias 3 at 2.50 V (model DTS 2500 mV) + LDO driver bias; AMIC3 analog select (0x345a bit 1);
    // ADC2 MUX = CH2_AMIC3 (0x3127 bits [5:3] = 3 -> 0x18); ADC2 clocks + normal mode + gain 18.
    ok = swrUpdate(dev, 0x3025, 0x3f, 0x1e) && swrUpdate(dev, 0x3409, 0xf0, 0xf0) && swrUpdate(dev, 0x3408, 0x10, 0x10) &&
         swrUpdate(dev, 0x3417, 0x01, 0x01) && swrUpdate(dev, 0x3072, 0x07, 0x01) && swrUpdate(dev, 0x3025, 0xc0, 0x40) &&
         swrUpdate(dev, 0x345a, 0x02, 0x02) && swrUpdate(dev, 0x3127, 0x38, 0x18) &&
         swrUpdate(dev, 0x3408, 0x18, 0x18) && swrUpdate(dev, 0x3457, 0x03, 0x02) && swrUpdate(dev, 0x300f, 0x20, 0x20) &&
         swrUpdate(dev, 0x3410, 0xf0, 0x30) && swrUpdate(dev, 0x3409, 0x20, 0x20) && swrUpdate(dev, 0x300f, 0x20, 0) &&
         swrUpdate(dev, 0x300f, 0x1f, 18);
    if (!ok) {
        capStage(-2);
        IOLog("QP_MIC_CAP st=%d dsp=%d asked=%d back=%d bytes=%d peak=%d mean=%d nz=%d\n",
              native_mic_capture[0], native_mic_capture[1], native_mic_capture[2], native_mic_capture[3],
              native_mic_capture[4], native_mic_capture[5], native_mic_capture[6], native_mic_capture[7]);
        return false;
    }
    capStage(3);
    // Slave data port 1 (ADC1/ADC2), channel 2, both banks: isochronous normal mode, 1 bit per sample, sample interval 2, offsets 0,
    // horizontal start and stop 15, lane 2; then prepare and enable the channel.
    for (uint16_t bank = 0; bank <= 0x10 && ok; bank += 0x10)
        ok = swrWrite(dev, (uint16_t)(0x122 + bank), 1) && swrWrite(dev, (uint16_t)(0x123 + bank), 0) && swrWrite(dev, (uint16_t)(0x124 + bank), 0) &&
             swrWrite(dev, (uint16_t)(0x125 + bank), 0) && swrWrite(dev, (uint16_t)(0x126 + bank), 0xff) && swrWrite(dev, (uint16_t)(0x128 + bank), 2);
    ok = ok && swrWrite(dev, 0x102, 0) && swrWrite(dev, 0x103, 0) && swrWrite(dev, 0x105, 0x02);
    for (uint16_t bank = 0; bank <= 0x10 && ok; bank += 0x10) ok = swrWrite(dev, (uint16_t)(0x120 + bank), 0x02);
    if (!ok) {
        capStage(-3);
        IOLog("QP_MIC_CAP st=%d dsp=%d asked=%d back=%d bytes=%d peak=%d mean=%d nz=%d\n",
              native_mic_capture[0], native_mic_capture[1], native_mic_capture[2], native_mic_capture[3],
              native_mic_capture[4], native_mic_capture[5], native_mic_capture[6], native_mic_capture[7]);
        return false;
    }
    // Master data port 2 in both banks: sample interval 1 (the device tree's value), offsets 0, lane 2, horizontal 0 to 15, word length 1,
    // channel 2 enabled.
    for (uint32_t bank = 0; bank < 2; ++bank) {
        wr32(m, 0x1224 + 0x40 * bank, 0x01u | 0x02u << 24);
        wr32(m, 0x1228 + 0x40 * bank, 0x02);
        wr32(m, 0x1234 + 0x40 * bank, 0xf0);
    }
    wr32(m, 0x122c, 0);
    capStage(4);
    // TX macro decimator 0: SWR_MIC1 (TX SWR_INPUT1 = SWR2 Port 2 ch2 = WCD939x/WCD938x ADC2) through SWR_MIC, 48 kHz, 150 Hz HPF.
    wr32(tx, 0x100, (rd32(tx, 0x100) & ~0xfu) | 2);
    wr32(tx, 0x104, (rd32(tx, 0x104) & ~3u) | 1);
    wr32(tx, 0x404, (rd32(tx, 0x404) & ~(3u << 5 | 3u << 1)) | 2u << 5);
    wr32(tx, 0x400, (rd32(tx, 0x400) & ~0x3fu) | 4 | 0x10);
    wr32(tx, 0x400, rd32(tx, 0x400) | 0x20);
    capStage(5);
    // The DSP's capture graphs.
    uint8_t b[GPR_MAX_PACKET];
    const ArFormat f = {kRate, 16, 1};
    auto capFailLog = [&](int err) {
        capStage(err);
        IOLog("QP_MIC_CAP st=%d dsp=%d asked=%d back=%d bytes=%d peak=%d mean=%d nz=%d\n",
              native_mic_capture[0], native_mic_capture[1], native_mic_capture[2], native_mic_capture[3],
              native_mic_capture[4], native_mic_capture[5], native_mic_capture[6], native_mic_capture[7]);
    };
    if (!command(ar_open_mic_device(b, sizeof b, kPort, ++gAudio.token), b, AR_OP_GRAPH_OPEN)) {capFailLog(-6); return false;}
    if (!command(ar_config_mic_device(b, sizeof b, kPort, ++gAudio.token, &f, 1), b, AR_OP_SET_CFG)) {capFailLog(-7); return false;}
    if (!command(ar_open_capture_stream(b, sizeof b, kPort, ++gAudio.token), b, AR_OP_GRAPH_OPEN)) {capFailLog(-8); return false;}
    if (!command(ar_config_capture_stream(b, sizeof b, kPort, ++gAudio.token, &f), b, AR_OP_SET_CFG)) {capFailLog(-9); return false;}
    // Leave both graphs stopped until the audio server requests input.
    IOSleep(300);
    wr32(tx, 0x400, rd32(tx, 0x400) & ~0x10u);
    capStage(7);
    gAudio.micReady = native_mic_capture[0] == 7;
    IOLog("QP_MIC_CAP st=%d dsp=%d asked=%d back=%d bytes=%d peak=%d mean=%d nz=%d\n",
          native_mic_capture[0], native_mic_capture[1], native_mic_capture[2], native_mic_capture[3],
          native_mic_capture[4], native_mic_capture[5], native_mic_capture[6], native_mic_capture[7]);
    return gAudio.micReady;
}

bool micBringUp() {
    const uint64_t t0 = nowMs();
    micStage(1);
    if (!micRail()) {micFail(1); return false;}
    // The codec out of reset (active low).
    Region reset;
    if (!mapRegion(kTlmm + qp_tlmm_ctl(kWcdResetPin), 0x1000, reset)) {micFail(2); return false;}
    wr32(reset.va, 4, 0);
    wr32(reset.va, 0, 1u << 9 | 7u << 6);   // GPIO, output, 16 mA
    IOSleep(20);
    wr32(reset.va, 4, 1u << 1);
    IOSleep(20);
    micStage(3);
    if (!micPrm()) {micFail(3); return false;}
    IOLog("QP_MIC prm=0x%x\n", (unsigned)native_mic_stats[1]);
    micStage(4);
    // TX SoundWire pins: clock gpio0, data gpio1/2/14 (function 1, 2 mA, data with bus hold), slew rate 1.
    Region lpi;
    if (!mapRegion(kLpassTlmm, 0xf000, lpi)) {micFail(4); return false;}
    static const struct {unsigned pin; uint32_t pull;} pins[] = {{0, 0}, {1, 2}, {2, 2}, {14, 2}};
    for (auto &p : pins) wr32(lpi.va, p.pin * 0x1000, (1u << 11) | (1u << 6) | (1u << 2) | p.pull);
    micStage(5);
    // VA macro frame sync generator (the TX macro's fsgen), then the TX macro MCLK and its SoundWire clock with a reset pulse.
    Region va, tx;
    if (!mapRegion(kVaMacro, 0x1000, va) || !mapRegion(kTxMacro, 0x1000, tx)) {micFail(5); return false;}
    wr32(va.va, 0x0, rd32(va.va, 0x0) | 1);
    wr32(va.va, 0x4, rd32(va.va, 0x4) | 3);
    wr32(va.va, 0x4, (rd32(va.va, 0x4) & ~2u) | 1);
    wr32(va.va, 0x80, rd32(va.va, 0x80) | 2);
    // On SM8550 the VA macro also gates the SoundWire master clock (its SWR control, reset pulse around the enable) and sets the mic
    // clock dividers to 1; i508 started the master with only the TX macro's gate and the master took no writes.
    for (uint32_t r = 0xd0; r <= 0xd8; r += 4) wr32(va.va, r, (rd32(va.va, r) & ~0xeeu) | 0xccu);
    wr32(va.va, 0x8, rd32(va.va, 0x8) | 2);
    wr32(va.va, 0x8, rd32(va.va, 0x8) | 1);
    wr32(va.va, 0x8, rd32(va.va, 0x8) & ~2u);
    wr32(tx.va, 0x90, rd32(tx.va, 0x90) | 1);
    wr32(tx.va, 0x0, rd32(tx.va, 0x0) | 1);
    wr32(tx.va, 0x4, rd32(tx.va, 0x4) | 1);
    wr32(tx.va, 0x8, rd32(tx.va, 0x8) | 2);
    wr32(tx.va, 0x8, rd32(tx.va, 0x8) | 1);
    wr32(tx.va, 0x8, rd32(tx.va, 0x8) & ~2u);
    native_mic_stats[10] = (int32_t)rd32(tx.va, 0x0);
    native_mic_stats[11] = (int32_t)rd32(va.va, 0x0);
    micStage(6);
    // The TX SoundWire master as the bus driver starts it: 50 rows x 16 columns, auto enumeration, no-ping limit, CPU execution
    // environment, clock start, 7 command retries, enable, pulse interrupts.
    if (!mapRegion(kSwrTx, 0x10000, gSwr.r)) {micFail(6); return false;}
    const uintptr_t m = gSwr.r.va;
    native_mic_stats[3] = (int32_t)rd32(m, 0x00);
    if ((rd32(m, 0x00) >> 24) != 2) {micFail(7); return false;}
    wr32(m, 0x008, 1);          // soft reset, as the bus driver does before it starts the master again
    IOSleep(1);
    wr32(m, 0x101c, 1u << 3 | 7u);
    wr32(m, 0x500, 1);
    wr32(m, 0x1048, (rd32(m, 0x1048) & ~(0x1fu << 17)) | 0x1fu << 17);
    wr32(m, 0x018, 1);
    wr32(m, 0x5060, 1);
    wr32(m, 0x314, 7u | 1u << 31);
    wr32(m, 0x004, 1);
    wr32(m, 0x004, 2);
    wr32(m, 0x5008, 0xffffffffu);
    wr32(m, 0x5004, 0x1ffff);
    wr32(m, 0x004, 3);
    for (unsigned i = 0; i < 500 && !(rd32(m, 0x5064) & 1); ++i) IOSleep(1);
    {
        const uint32_t txr[4] = {0x0, 0x4, 0x8, 0x90}, var[3] = {0x0, 0x8, 0x80}, mr[7] = {0x4, 0x18, 0x1044, 0x104c, 0x5060, 0x5064, 0x5000};
        unsigned k = 0;
        for (uint32_t r : txr) native_mic_regs[k++] = rd32(tx.va, r);
        for (uint32_t r : var) native_mic_regs[k++] = rd32(va.va, r);
        for (uint32_t r : mr) native_mic_regs[k++] = rd32(m, r);
        native_mic_regs[k++] = rd32(lpi.va, 0);
        native_mic_regs[k++] = rd32(lpi.va, 0x1000);
    }
    native_mic_stats[4] = (int32_t)rd32(m, 0x5064);
    native_mic_stats[13] = (int32_t)rd32(m, 0x100);
    micStage(7);
    // The codec attaches and is enumerated (device number 1).
    uint32_t slaves = 0;
    for (unsigned i = 0; i < 200 && !((slaves = rd32(m, 0x1090)) & 0x3fffcu); ++i) IOSleep(5);
    native_mic_stats[5] = (int32_t)slaves;
    native_mic_stats[12] = (int32_t)rd32(m, 0x5000);
    native_mic_stats[6] = (int32_t)rd32(m, 0x530 + 8);
    native_mic_stats[7] = (int32_t)rd32(m, 0x534 + 8);
    IOLog("QP_MIC swr ver=0x%x link=0x%x slaves=0x%x irq=0x%x id=%08x/%08x tx0=0x%x va0=0x%x lpi0=0x%x\n",
          (unsigned)native_mic_stats[3], (unsigned)native_mic_stats[4], (unsigned)native_mic_stats[5],
          (unsigned)native_mic_stats[12], (unsigned)native_mic_stats[6], (unsigned)native_mic_stats[7],
          (unsigned)native_mic_stats[10], (unsigned)native_mic_stats[11], native_mic_regs[14]);
    if (!(slaves & 0x3fffcu)) {micFail(8); return false;}
    unsigned dev = 1;
    while (dev < 11 && ((slaves >> (2 * dev)) & 3) == 0) ++dev;
    micStage(8);
    uint8_t efuse = 0, id0 = 0, id1 = 0;
    if (swrRead((uint8_t)dev, 0x34b0, &efuse)) native_mic_stats[8] = efuse;
    if (swrRead((uint8_t)dev, 0x50, &id0) && swrRead((uint8_t)dev, 0x51, &id1)) native_mic_stats[9] = id0 | id1 << 8;   // SCP_DevId_0/1
    native_mic_stats[15] = (int32_t)(nowMs() - t0);
    IOLog("QP_MIC dev=%u efuse=0x%x id=0x%04x ms=%d\n", dev, (unsigned)native_mic_stats[8], (unsigned)native_mic_stats[9], native_mic_stats[15]);
    micStage(9);
    micStream((uint8_t)dev, tx.va, m);
    return true;
}

bool publishService() {
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) return false;
    native_audio_service_static_init();
    if (OSMetaClass::postModLoad(handle)) return false;
    qcom_audio_service_start();
    return true;
}

void audioThread(void *, wait_result_t) {
    thread_set_thread_name(current_thread(), "audio");
    const uint64_t start = nowMs();
    stage(50);
    static const QcomAdspClient client = {dspState, dspReceive};
    gAudio.channel = qcom_adsp_channel("adsp_apps", kIntentSize, kIntentCount, 0, &client, nullptr);
    if (!gAudio.channel) {fail(50); return;}
    if (!waitUp(60000)) {fail(51); return;}
    stage(51);
    if (!dspReady()) return;
    stage(52);
    if (!gAudio.mode) {
        IOLog("QP_AUDIO GPR ready status=%d answers=%d\n", native_audio_stats[1], native_audio_stats[2]);
        return;
    }
    if (gAudio.mode == kAmpInventory) {
        if (!setupPins(false)) {fail(20); return;}
        if (!setupClocks()) {fail(30); return;}
        if (!setupBus(0)) {fail(31); return;}
        for (unsigned amp = 0; amp < AW_AMPS; ++amp) {
            uint16_t id = 0;
            const bool ok = awRead(amp, AW_REG_ID, &id);
            IOLog("QP_AUDIO amp addr=%02x read=%d id=%04x\n", aw882xx_addr(amp), ok, id);
        }
        return;
    }
    stage(10);
    if (!setupBuffer() || !setupShared()) {fail(10); return;}
    if (!setupSmmu()) {fail(11); return;}
    stage(20);
    if (!setupPins()) {fail(20); return;}
    stage(30);
    if (!setupClocks()) {fail(30); return;}
    if (!setupBus(0)) {fail(31); return;}
    stage(40);
    if (!setupAmps()) {fail(40); return;}
    if (!openGraphs()) return;
    stage(56);
    if (gAudio.mode & 4) micBringUp();
    if (!publishService()) {fail(58); return;}
    const uint32_t readyBits = QcomAudioOutputReady | (gAudio.micReady ? QcomAudioInputReady : 0u);
    __atomic_store_n(&gAudio.ctl->state, gAudio.ctl->state | readyBits, __ATOMIC_RELEASE);
    __atomic_store_n(&gAudio.serving, 1u, __ATOMIC_RELEASE);
    native_audio_stats[15] = (int32_t)(nowMs() - start);
    stage(60);
    if (qp_registry_set) {
        qp_registry_set(2, 2, 0, (int32_t)readyBits);
        if (qp_registry_log) qp_registry_log("audio");
    }
    IOLog("QP_AUDIO ready st=%d status=%d amps=%x lock=%x err=%x smmu=%x bus=%x svc=%d mic=%d cap=%d ms=%d\n",
          native_audio_stats[0], native_audio_stats[1], native_audio_stats[6], native_audio_stats[7],
          native_audio_stats[8], native_audio_stats[9], native_audio_stats[10], native_audio_service[0],
          native_mic_stats[0], native_mic_capture[0], native_audio_stats[15]);
    serve();
}
}  // namespace

// The plug-in's record of unanswered properties (QcomAudioDiag in the control page), for the log.
extern "C" const QcomAudioDiag *qcom_audio_diag(void) {
    return gAudio.ctl ? reinterpret_cast<const QcomAudioDiag *>(reinterpret_cast<const uint8_t *>(gAudio.ctl) + QCOM_AUDIO_DIAG_OFFSET) : nullptr;
}

extern "C" IOBufferMemoryDescriptor *qcom_audio_memory(uint32_t type) {
    if (!__atomic_load_n(&gAudio.serving, __ATOMIC_ACQUIRE)) return nullptr;
    IOBufferMemoryDescriptor *m = type == QcomAudioMemoryControl ? gAudio.control.get() : type == QcomAudioMemoryOutput ? gAudio.outRing.get() :
                                  type == QcomAudioMemoryInput ? gAudio.inRing.get() : nullptr;
    if (m) m->retain();
    return m;
}

// [audio-requests]: the plug-in's last 16 requests, each ms since boot << 4 | selector, oldest first from [16] (the next slot).
extern "C" {volatile uint64_t native_audio_requests[17];}
extern "C" int qcom_audio_request(uint32_t selector) {
    if (!__atomic_load_n(&gAudio.serving, __ATOMIC_ACQUIRE)) return -1;
    const uint64_t slot = __atomic_fetch_add(&native_audio_requests[16], 1, __ATOMIC_RELAXED) % 16;
    native_audio_requests[slot] = nowMs() << 4 | (selector & 15);
    IOLog("QP_AUDIO_REQ sel=%u\n", selector);
    switch (selector) {
    case QcomAudioStartOutput: __atomic_or_fetch(&gAudio.want, QcomAudioOutputRunning, __ATOMIC_ACQ_REL); break;
    case QcomAudioStopOutput: __atomic_and_fetch(&gAudio.want, ~uint32_t(QcomAudioOutputRunning), __ATOMIC_ACQ_REL); break;
    case QcomAudioStartInput: __atomic_or_fetch(&gAudio.want, QcomAudioInputRunning, __ATOMIC_ACQ_REL); break;
    case QcomAudioStopInput: __atomic_and_fetch(&gAudio.want, ~uint32_t(QcomAudioInputRunning), __ATOMIC_ACQ_REL); break;
    default: return -1;
    }
    IOLockWakeup(gAudio.lock, &gAudio.ringCount, false);
    return 0;
}

extern "C" void qcom_audio_probe(void) {
    unsigned mode = 0, adsp = 0, diagnostic = 0;
    if (!PE_parse_boot_argn("adsp", &adsp, sizeof adsp) || adsp != 3 || native_audio_stats[0]) return;
    if (PE_parse_boot_argn("qp-gpr", &diagnostic, sizeof diagnostic) && diagnostic == 1) {
        mode = 0; // GPR handshake only, no DMA, pin, amplifier or microphone changes.
    } else if (PE_parse_boot_argn("qp-aw", &diagnostic, sizeof diagnostic) && diagnostic == 1) {
        mode = kAmpInventory;
    } else if (!PE_parse_boot_argn("audio", &mode, sizeof mode) || (mode != 1 && mode != 5)) return;
    gAudio.mode = mode;
    native_audio_stats[0] = 1;
    if (!qcom_adsp_channel || !qcom_adsp_send) {fail(1); return;}
    gAudio.lock = IOLockAlloc();
    gAudio.ringLock = IOSimpleLockAlloc();
    gAudio.ring = static_cast<Audio::RingSlot *>(IOMallocData(kRing * sizeof(Audio::RingSlot)));
    if (!gAudio.lock || !gAudio.ringLock || !gAudio.ring) {fail(2); return;}
    memset(gAudio.ring, 0, kRing * sizeof(Audio::RingSlot));
    thread_t thread;
    if (kernel_thread_start(audioThread, nullptr, &thread) != KERN_SUCCESS) {fail(3); return;}
    thread_deallocate(thread);
}
