// SPDX-License-Identifier: BSD-2-Clause-Patent
// FastRPC listener for ADSP sensors static PD ("fastrpcglink-apps-dsp").
// Serves read-only stock sensor inputs from /private/var/ngpu/sensors and maintains
// the DSP's volatile sensor registry under /mnt/vendor/persist/sensors in memory.
#include "QcomSensorRpc.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#include <kern/clock.h>
#include <mach/mach_time.h>
#include <string.h>
#include "AppsSmmuLock.h"

extern "C" {
#include "QcomAdsp.h"
int qcom_fw_open(const char *path, void **handle, uint64_t *size) __attribute__((weak_import));
int qcom_fw_read(void *handle, uint64_t offset, void *to, size_t length) __attribute__((weak_import));
void qcom_fw_close(void *handle) __attribute__((weak_import));
QcomAdspChannel *qcom_adsp_channel(const char *, uint32_t, uint32_t, int, const QcomAdspClient *, void *) __attribute__((weak_import));
int qcom_adsp_send(QcomAdspChannel *, const void *, uint32_t) __attribute__((weak_import));
}

namespace {

struct Window {
    IOMemoryMap *map;
    volatile uint8_t *va;
};

bool mapWindow(Window &w, uint64_t base, uint64_t size) {
    IODeviceMemory *memory = IODeviceMemory::withRange(base, size);
    w.map = memory ? memory->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
    if (memory) memory->release();
    w.va = w.map ? reinterpret_cast<volatile uint8_t *>(w.map->getVirtualAddress()) : nullptr;
    return w.va != nullptr;
}

uint32_t rd(const Window &w, uint64_t at) {
    return *reinterpret_cast<volatile uint32_t *>(w.va + at);
}

void wr(const Window &w, uint64_t at, uint32_t value) {
    *reinterpret_cast<volatile uint32_t *>(w.va + at) = value;
    __asm__ volatile("dsb sy" ::: "memory");
}

// ---- Volatile in-memory /mnt/vendor/persist/sensors registry ----
struct RegistryFile {
    RegistryFile *next;
    char name[192];
    uint8_t *bytes;
    uint32_t size, capacity, inode, bytesRead;
    bool directory;
};

RegistryFile *gRegFiles = nullptr;
unsigned gRegCount = 0, gRegBytes = 0;

bool registryDirectory(const char *s) {
    static const char root[] = "/mnt/vendor/persist/sensors";
    if (!s || strncmp(s, root, sizeof(root) - 1)) return false;
    const char *suffix = s + sizeof(root) - 1;
    return !*suffix || !strcmp(suffix, "/registry/registry") || !strcmp(suffix, "/registry");
}

bool registryPath(const char *s) {
    static const char prefix[] = "/mnt/vendor/persist/sensors/";
    if (!s || strncmp(s, prefix, sizeof(prefix) - 1) || !s[sizeof(prefix) - 1] || strlen(s) >= 192) {
        return false;
    }
    for (const char *p = s; *p; ++p) {
        if ((*p == '/' || *p == '.') && p[1] == *p) return false;
    }
    return true;
}

RegistryFile *registryFind(const char *name, bool create) {
    const bool baseDir = registryDirectory(name);
    if (!baseDir && !registryPath(name)) return nullptr;
    for (auto *f = gRegFiles; f; f = f->next) {
        if (!strcmp(f->name, name)) return f;
    }
    if ((!create && !baseDir) || gRegCount >= 1024u) return nullptr;
    auto *f = static_cast<RegistryFile *>(IOMallocData(sizeof(RegistryFile)));
    if (!f) return nullptr;
    memset(f, 0, sizeof(*f));
    memcpy(f->name, name, strlen(name) + 1);
    f->next = gRegFiles;
    gRegFiles = f;
    f->inode = ++gRegCount;
    f->directory = baseDir;
    return f;
}

bool registryWrite(RegistryFile *f, unsigned pos, const uint8_t *src, unsigned n) {
    if (pos > 65536u || n > 65536u - pos) return false;
    if (!n) return true;
    const unsigned end = pos + n;
    if (end > f->capacity) {
        const unsigned cap = (end + 255u) & ~255u;
        if (gRegBytes + cap - f->capacity > 2u * 1024u * 1024u) return false;
        auto *v = static_cast<uint8_t *>(IOMallocData(cap));
        if (!v) return false;
        memset(v, 0, cap);
        if (f->bytes) {
            memcpy(v, f->bytes, f->size);
            IOFreeData(f->bytes, f->capacity);
        }
        gRegBytes += cap - f->capacity;
        f->bytes = v;
        f->capacity = cap;
    }
    if (pos > f->size) memset(f->bytes + f->size, 0, pos - f->size);
    memcpy(f->bytes + pos, src, n);
    if (end > f->size) f->size = end;
    return true;
}

// ---- FastRPC listener file methods ----
struct SensorBuffer {
    uint8_t *data;
    uint32_t size;
    uint32_t word(unsigned offset = 0) const {
        uint32_t value = 0;
        if (offset <= size && size - offset >= 4) memcpy(&value, data + offset, 4);
        return value;
    }
    const char *string() const {
        if (!size || !data || data[size - 1] || strnlen(reinterpret_cast<const char *>(data), size) != size - 1) {
            return nullptr;
        }
        return reinterpret_cast<const char *>(data);
    }
};

struct SensorReader {
    void *file;
    uint64_t size, position;
    RegistryFile *scratch;
    bool writable, append;
    RegistryFile *cursor;
};

SensorReader *gReaders = nullptr;
unsigned gReverseCalls = 0, gFileAttempts = 0;

bool allowedInput(const char *name) {
    if (!name || strlen(name) > 160) return false;
    for (const char *p = name; *p; ++p) {
        if ((*p == '.' || *p == '/') && *p == p[1]) return false;
    }
    return !strncmp(name, "/vendor/etc/sensors/", 20) || !strncmp(name, "/sys/devices/soc0/", 18);
}

int openSensorInput(const char *name, const char *mode, uint8_t *result) {
    if (!gReaders) {
        gReaders = static_cast<SensorReader *>(IOMallocData(16 * sizeof(SensorReader)));
        if (!gReaders) return 12;
        memset(gReaders, 0, 16 * sizeof(SensorReader));
    }
    if (!name || !mode || !*mode) return 2;
    const bool scratch = registryPath(name);
    if (!scratch && (!allowedInput(name) || (strcmp(mode, "r") && strcmp(mode, "rb")))) return 2;
    if (*mode != 'r' && *mode != 'w' && *mode != 'a') return 22;
    bool writable = *mode != 'r';
    for (const char *m = mode + 1; *m; ++m) {
        if (*m == '+') writable = true;
        else if (*m != 'b') return 22;
    }
    char path[200];
    for (unsigned i = 0; i < 16; ++i) {
        auto &r = gReaders[i];
        if (r.file || r.scratch) continue;
        int rc = 0;
        if (scratch) {
            r.scratch = registryFind(name, *mode != 'r');
            if (!r.scratch) return 2;
            if (r.scratch->directory) {
                r = {};
                return 21;
            }
            if (*mode == 'w') r.scratch->size = 0;
            r.size = r.scratch->size;
            r.writable = writable;
            r.append = *mode == 'a';
        } else {
            if (!qcom_fw_open) return 2;
            snprintf(path, sizeof(path), "/private/var/ngpu/sensors%s", name);
            rc = qcom_fw_open(path, &r.file, &r.size);
        }
        if (!rc) {
            uint32_t handle = i + 1;
            memcpy(result, &handle, 4);
            r.position = r.append ? r.size : 0;
        }
        if (++gFileAttempts <= 6 || (gFileAttempts % 128u) == 0) {
            IOLog("QP_SSC_FILE op=0 rc=%d path=%s\n", rc, name);
        }
        return rc ? 2 : 0;
    }
    return 1;
}

int sensorFileMethod(uint32_t handle, uint32_t sc, SensorBuffer *in, SensorBuffer *out) {
    constexpr unsigned stdHandle = 0x535444u;
    if (!handle && sc == 0x20200u && in[0].size >= 8 && out[0].size >= 8) {
        const char *module = in[1].string();
        if (!module || strcmp(module, "apps_std")) return 0x3e;
        memcpy(out[0].data, &stdHandle, 4);
        return 0;
    }
    if (!handle && sc == 0x01010200u && in[0].word() == stdHandle && out[0].size >= 4) return 0;
    if (handle == stdHandle && sc == 0x1d020000u) {
        const char *path = in[1].string();
        if (registryFind(path, false)) return 17;
        auto *dir = registryFind(path, true);
        if (!dir) return 2;
        dir->directory = true;
        return 0;
    }
    if (handle == stdHandle && sc == 0x1a020100u && out[0].size >= 8) {
        auto *dir = registryFind(in[1].string(), false);
        if (!dir || !dir->directory || !gReaders) return 2;
        for (unsigned i = 0; i < 16; ++i) {
            if (gReaders[i].file || gReaders[i].scratch) continue;
            gReaders[i].scratch = dir;
            gReaders[i].cursor = gRegFiles;
            uint64_t id = i + 1;
            memcpy(out[0].data, &id, 8);
            return 0;
        }
        return 24;
    }
    if (handle == stdHandle && sc == 0x18020000u) {
        auto *file = registryFind(in[1].string(), false);
        if (!file || file->directory) return 2;
        file->name[0] = 0;
        return 0;
    }
    if (handle == stdHandle && sc == 0x1f030000u && in[0].word() == 33u) {
        auto *file = registryFind(in[1].string(), false);
        const char *dest = in[2].string();
        if (!file || file->directory || !registryPath(dest)) return 2;
        auto *old = registryFind(dest, false);
        if (old && old->directory) return 21;
        if (old) old->name[0] = 0;
        memcpy(file->name, dest, strlen(dest) + 1);
        return 0;
    }
    if (handle == stdHandle && sc == 0x1f020100u && in[0].word() == 31u && out[0].size >= 96) {
        const char *name = in[1].string();
        auto *entry = registryFind(name, false);
        if (entry && entry->directory) {
            const uint32_t mode = 0040755u, links = 2u;
            const uint64_t ino = entry->inode;
            memcpy(out[0].data + 16, &ino, 8);
            memcpy(out[0].data + 24, &mode, 4);
            memcpy(out[0].data + 28, &links, 4);
            return 0;
        }
        uint32_t fd = 0;
        const int rc = openSensorInput(name, "r", reinterpret_cast<uint8_t *>(&fd));
        if (rc) return rc;
        auto &r = gReaders[fd - 1];
        const uint32_t mode = 0100444u;
        memcpy(out[0].data + 24, &mode, 4);
        memcpy(out[0].data + 40, &r.size, 8);
        if (r.file && qcom_fw_close) qcom_fw_close(r.file);
        r = {};
        return 0;
    }
    if (handle != stdHandle || in[0].size < 4) return 0x14;
    if (sc == 0x30100u && out[0].size >= 4) {
        return openSensorInput(in[1].string(), in[2].string(), out[0].data);
    }
    if (sc == 0x13050100u && out[0].size >= 4) {
        return openSensorInput(in[3].string(), in[4].string(), out[0].data);
    }
    const unsigned fd = in[0].word();
    if (!gReaders || !fd || fd > 16 || (!gReaders[fd - 1].file && !gReaders[fd - 1].scratch)) return 2;
    auto &r = gReaders[fd - 1];
    if (r.scratch && r.scratch->directory) {
        if (sc == 0x1b010000u) {
            r = {};
            return 0;
        }
        if (sc != 0x1c010100u || out[0].size < 264) return 14;
        const unsigned length = (unsigned)strlen(r.scratch->name);
        while (r.cursor) {
            auto *item = r.cursor;
            r.cursor = item->next;
            if (strncmp(r.scratch->name, item->name, length) || item->name[length] != '/') continue;
            const char *base = item->name + length + 1;
            if (!*base || strchr(base, '/')) continue;
            memcpy(out[0].data, &item->inode, 4);
            memcpy(out[0].data + 4, base, strlen(base) + 1);
            return 0;
        }
        const uint32_t eof = 1u;
        memcpy(out[0].data + 260, &eof, 4);
        return 0;
    }
    if (r.scratch) r.size = r.scratch->size;
    switch (sc) {
    case 0x02010000u:
    case 0x17010000u:
        return 0;
    case 0x05020100u: {
        const unsigned n = in[0].word(4);
        if (!r.scratch || !r.writable || in[0].size < 8 || n > in[1].size || out[0].size < 8) return 14;
        if (r.append) r.position = r.size;
        if (!registryWrite(r.scratch, (unsigned)r.position, in[1].data, n)) return 28;
        r.position += n;
        r.size = r.scratch->size;
        memcpy(out[0].data, &n, 4);
        return 0;
    }
    case 0x03010000u:
        if (r.file && qcom_fw_close) qcom_fw_close(r.file);
        r = {};
        return 0;
    case 0x0b010000u:
        r.position = 0;
        return 0;
    case 0x0a010100u:
        if (out[0].size < 8) return 14;
        memcpy(out[0].data, &r.size, 8);
        return 0;
    case 0x08010100u:
    case 0x0c010100u:
    case 0x0d010100u: {
        if (out[0].size < 4) return 14;
        const uint32_t value = (sc == 0x08010100u) ? (uint32_t)r.position
                             : ((sc == 0x0c010100u && r.position >= r.size) ? 1u : 0u);
        memcpy(out[0].data, &value, 4);
        return 0;
    }
    case 0x09010000u: {
        if (in[0].size < 12) return 14;
        const unsigned origin = in[0].word(8);
        if (origin > 2) return 14;
        const int64_t basePos = (origin == 1) ? (int64_t)r.position : (origin == 2 ? (int64_t)r.size : 0);
        const int64_t target = basePos + (int32_t)in[0].word(4);
        if (target < 0 || (uint64_t)target > r.size) return 14;
        r.position = (uint64_t)target;
        return 0;
    }
    case 0x04010200u:
    case 0x14010200u: {
        const bool line = (sc == 0x14010200u);
        const uint32_t requested = in[0].word(4);
        if (in[0].size < 8 || requested > out[1].size || (line && !requested) || out[0].size < (line ? 4u : 8u)) {
            return 14;
        }
        uint32_t n = requested - (line ? 1u : 0u);
        const uint64_t left = (r.position < r.size) ? (r.size - r.position) : 0;
        if (n > left) n = (uint32_t)left;
        if (n && r.scratch) {
            memcpy(out[1].data, r.scratch->bytes + r.position, n);
        } else if (n && (!qcom_fw_read || qcom_fw_read(r.file, r.position, out[1].data, n))) {
            return 1;
        }
        if (line) {
            for (unsigned j = 0; j < n; ++j) {
                if (out[1].data[j] == '\n') {
                    n = j + 1;
                    break;
                }
            }
            memset(out[1].data + n, 0, requested - n);
        }
        if (r.scratch) r.scratch->bytesRead += n;
        r.position += n;
        const uint32_t eof = (r.position >= r.size) && (line ? !n : n < requested);
        memcpy(out[0].data, line ? &eof : &n, 4);
        if (!line) memcpy(out[0].data + 4, &eof, 4);
        return 0;
    }
    default:
        return 0x14;
    }
}

int dispatchSensorRequest(uint32_t handle, uint32_t sc, uint8_t *request, unsigned size,
                          uint8_t *reply, unsigned cap, unsigned *used) {
    const unsigned ni = (sc >> 16) & 255u;
    const unsigned no = (sc >> 8) & 255u;
    if (!ni || ni > 5 || no > 2 || (sc & 255u)) return 14;
    SensorBuffer in[5] = {}, out[2] = {};
    unsigned at = 0, produced = 0;
    for (unsigned i = 0; i < ni + no; ++i) {
        if (at > size || size - at < 4) return 14;
        uint32_t n = 0;
        memcpy(&n, request + at, 4);
        at += 4;
        if (i < ni) {
            if (n) at = (at + 7u) & ~7u;
            if (at > size || n > size - at) return 14;
            in[i] = {request + at, n};
            at += n;
        } else {
            if (produced > cap || cap - produced < 4) return 14;
            memcpy(reply + produced, &n, 4);
            produced += 4;
            if (n) produced = (produced + 7u) & ~7u;
            if (produced > cap || n > cap - produced) return 14;
            out[i - ni] = {reply + produced, n};
            produced += n;
        }
    }
    const int rc = sensorFileMethod(handle, sc, in, out);
    *used = rc ? 0 : produced;
    return rc;
}

// ---- SMMU context setup + GLINK FastRPC transport ----
constexpr unsigned kRpcPages = 8, kReverseCap = 12288;
constexpr uint32_t kSensorIova = 0x10000000u;
constexpr uint64_t kSensorRpcAddress = (UINT64_C(4) << 32) | kSensorIova;

enum SensorRpcStep {
    kStepAttachPd = 1,
    kStepInitListener,
    kStepOpenDefaultListener,
    kStepRegisterListener,
    kStepWaitForRequest,
    kStepQueryCapabilities
};

unsigned gAttempt = 0;
uint64_t gRpcDeadline = 0;
uint64_t gReverseLogDeadline = 0;
SensorRpcStep gStep = kStepQueryCapabilities;
bool gNamedAttach = false;
unsigned gBankOffset = 0;
Window gSmmu{};
IOBufferMemoryDescriptor *gMemory = nullptr;
QcomAdspChannel *gChannel = nullptr;
bool gRpcReady = false, gRpcSent = false;
uint8_t *gPage = nullptr;
uint32_t gDefaultHandle = 0;
uint32_t gLastReverseSc = 0;
int gLastReverseStatus = 0;

uint64_t rpcContext(SensorRpcStep step) {
    return (uint64_t(step + gAttempt * 8u) << 16) | 0x40u | (step == kStepQueryCapabilities ? 0u : 2u);
}

int prepareSensorRpc() {
    constexpr unsigned page = 4096;
    if (!mapWindow(gSmmu, 0x15000000ULL, 0xd0000ULL)) return -1;
    gMemory = IOBufferMemoryDescriptor::inTaskWithOptions(
        kernel_task,
        (IOOptionBits)kIODirectionInOut | (IOOptionBits)kIOMemoryPhysicallyContiguous | (IOOptionBits)kIOMemoryMapperNone,
        (3u + kRpcPages) * page,
        page);
    if (!gMemory) return -2;
    IOByteCount contiguous = 0;
    const uint64_t pa = gMemory->getPhysicalSegment(0, &contiguous, kIOMemoryMapperNone);
    auto *v = static_cast<uint8_t *>(gMemory->getBytesNoCopy());
    if (!v || !pa || (pa & (page - 1)) || contiguous < (3u + kRpcPages) * page || pa + (3u + kRpcPages) * page > (UINT64_C(1) << 40)) {
        return -3;
    }
    memset(v, 0, (3u + kRpcPages) * page);
    auto *l1 = reinterpret_cast<uint64_t *>(v);
    auto *l2 = reinterpret_cast<uint64_t *>(v + page);
    auto *l3 = reinterpret_cast<uint64_t *>(v + 2u * page);
    l1[kSensorIova >> 30] = (pa + page) | 3u;
    l2[(kSensorIova >> 21) & 511u] = (pa + 2u * page) | 3u;
    for (unsigned i = 0; i < kRpcPages; ++i) {
        l3[((kSensorIova >> 12) & 511u) + i] = (pa + (3u + i) * page) | UINT64_C(0x60000000000f43);
    }
    gPage = v + 3u * page;
    for (unsigned off = 0; off < (3u + kRpcPages) * page; off += 64u) {
        __asm__ volatile("dc civac, %0" :: "r"(v + off) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");

    AppsSmmuLock guard;
    if (!guard.ready()) return -4;
    auto read = [](unsigned off) { return rd(gSmmu, off); };
    auto write = [](unsigned off, uint32_t val) { wr(gSmmu, off, val); };

    const uint32_t id0 = read(0x20), id1 = read(0x24), id2 = read(0x28);
    const unsigned slots = id0 & 255u;
    const unsigned banks = id1 & 255u;
    const unsigned basePages = 1u << (((id1 >> 28) & 7u) + 1u);
    if (!(id0 & (1u << 30)) || !(id2 & (1u << 12)) || (id1 >> 31) || !slots || slots > 128u ||
        banks < 2u || banks > 128u || (banks + basePages) * page > 0xd0000u) {
        return -5;
    }

    bool used[128] = {};
    unsigned freeSlots[2] = {}, found = 0;
    constexpr uint16_t ids[] = {0x1004u, 0x1044u};
    constexpr uint16_t masks[] = {0x80u, 0x20u};
    for (unsigned i = 0; i < slots; ++i) {
        const uint32_t match = read(0x800u + 4u * i);
        if (!(match >> 31)) {
            if (found < 2u) freeSlots[found++] = i;
            continue;
        }
        const unsigned mask = (match >> 16) & 0x7fffu;
        for (unsigned n = 0; n < 2u; ++n) {
            if (!((match ^ ids[n]) & 0x7fffu & ~(mask | masks[n]))) return -6;
        }
        const uint32_t route = read(0xc00u + 4u * i);
        if (!(route & 0x30000u) && (route & 255u) < 128u) used[route & 255u] = true;
    }
    if (found != 2u) return -7;

    unsigned bank = banks - 1u;
    const unsigned stage2Banks = (id1 >> 16) & 255u;
    while (bank && bank >= stage2Banks) {
        const uint32_t control = read((basePages + bank) * page);
        if (!used[bank] && !(control & 1u)) break;
        --bank;
    }
    if (!bank || bank < stage2Banks) return -8;

    const unsigned cb = (basePages + bank) * page;
    gBankOffset = cb;
    IOLog("QP_SSC_RPC attach bank=%u sctlr=0x%x\n", bank, read(cb));
    write(cb, 0);
    if (read(cb) != 0) return -9;
    write(0x1800u + bank * 4u, 1u);
    write(0x1000u + bank * 4u, 0x10000u);
    if (read(0x1800u + bank * 4u) != 1u || read(0x1000u + bank * 4u) != 0x10000u) return -9;
    write(cb + 0x20u, uint32_t(pa));
    write(cb + 0x24u, uint32_t(pa >> 32));
    write(cb + 0x10u, 2u);
    write(cb + 0x30u, 32u | (1u << 23));
    write(cb + 0x38u, 0xffu);
    write(cb + 0x618u, 0);
    write(cb + 0x7f0u, 0);
    unsigned spin = 10000;
    while ((read(cb + 0x7f4u) & 1u) && --spin) {}
    if (!spin || read(cb + 0x20u) != uint32_t(pa) || read(cb + 0x24u) != uint32_t(pa >> 32)) return -10;
    write(cb, 0x61u);
    if (!(read(cb) & 1u)) return -11;

    uint32_t prevRoutes[2] = {read(0xc00u + 4u * freeSlots[0]), read(0xc00u + 4u * freeSlots[1])};
    auto undo = [&](unsigned last) {
        for (unsigned i = 0; i <= last; ++i) {
            write(0x800u + 4u * freeSlots[i], 0);
            write(0xc00u + 4u * freeSlots[i], prevRoutes[i]);
        }
        write(cb, 0);
    };
    for (unsigned n = 0; n < 2u; ++n) {
        const uint32_t match = 0x80000000u | (uint32_t(masks[n]) << 16) | ids[n];
        const unsigned slot = freeSlots[n];
        write(0xc00u + 4u * slot, bank);
        if (read(0xc00u + 4u * slot) != bank) { undo(n); return -12; }
        write(0x800u + 4u * slot, match);
        if (read(0x800u + 4u * slot) != match) { undo(n); return -13; }
    }
    return 0;
}

int sendSensorCall(SensorRpcStep step, uint32_t handle, uint32_t scalars) {
    struct Message {
        uint32_t pid, tid;
        uint64_t context;
        uint32_t handle, scalars;
        uint64_t address, size;
    } msg = {
        (step == kStepAttachPd || step == kStepQueryCapabilities) ? 0u : 1u,
        1u,
        rpcContext(step),
        handle,
        scalars,
        (scalars & 0xffffffu) ? kSensorRpcAddress : 0u,
        4096u
    };
    static_assert(sizeof(msg) == 40, "adsprpc smq_msg");
    const unsigned flushBytes = (step == kStepWaitForRequest) ? kRpcPages * 4096u : 4096u;
    for (unsigned off = 0; off < flushBytes; off += 64u) {
        __asm__ volatile("dc civac, %0" :: "r"(gPage + off) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
    const int rc = qcom_adsp_send ? qcom_adsp_send(gChannel, &msg, sizeof(msg)) : -1;
    if (step != kStepWaitForRequest || !gReverseCalls || rc) {
        IOLog("QP_SSC_RPC step=%d rc=%d scalars=0x%x\n", (int)step, rc, scalars);
    }
    return rc;
}

void listenerBuffers(const uint32_t *size, unsigned count = 4, bool reverse = false) {
    memset(gPage, 0, 4096);
    auto *args = reinterpret_cast<uint64_t *>(gPage);
    auto *list = reinterpret_cast<uint32_t *>(gPage + 16u * count);
    auto *pages = reinterpret_cast<uint64_t *>(gPage + 24u * count);
    constexpr unsigned offsets[] = {768, 896, 1024, 1152};
    for (unsigned i = 0; i < count; ++i) {
        if (!size[i]) continue;
        const unsigned off = (reverse && i == 1) ? 4096u : ((reverse && i == 3) ? 16384u : offsets[i]);
        args[i * 2] = kSensorIova + off;
        args[i * 2 + 1] = size[i];
        list[i * 2] = 1u;
        list[i * 2 + 1] = i;
        pages[i * 2] = kSensorRpcAddress + (off & ~4095u);
        pages[i * 2 + 1] = (off % 4096u + size[i] + 4095u) & ~4095u;
    }
}

void invokeAttach() {
    const uint32_t sizes[] = {gNamedAttach ? 8u : 4u, 8u};
    listenerBuffers(sizes, gNamedAttach ? 2u : 1u);
    const uint32_t input[] = {1u, 8u};
    memcpy(gPage + 768, input, sizes[0]);
    if (gNamedAttach) memcpy(gPage + 896, "sscrpcd", 8);
    gStep = kStepAttachPd;
    sendSensorCall(gStep, 1u, gNamedAttach ? 0x0c020000u : 0x10000u);
}

void rpcState(void *, int up) {
    IOLog("QP_SSC_RPC glink up=%d\n", up);
    if (!up) {
        gRpcDeadline = 0;
        return;
    }
    if (!gRpcReady || gRpcSent) return;
    clock_interval_to_deadline(1000, kMillisecondScale, &gRpcDeadline);
}

void rpcReceive(void *, const uint8_t *data, uint32_t length) {
    if (length != 12u && length != 16u && length != 24u) return;
    uint64_t context = 0;
    uint32_t result = 0;
    memcpy(&context, data, 8);
    memcpy(&result, data + 8, 4);
    if (length == 24u) {
        uint32_t flags = 0, version = 0;
        memcpy(&flags, data + 12, 4);
        memcpy(&version, data + 20, 4);
        if (version != 2u || (flags != 0u && flags != 3u)) return;
    }
    if ((context & ~UINT64_C(3)) != (rpcContext(gStep) & ~UINT64_C(3))) return;
    if (gStep != kStepWaitForRequest || !gReverseCalls || result) {
        IOLog("QP_SSC_RPC rx step=%d result=%u len=%u\n", (int)gStep, result, length);
    }
    if (result && (gStep == kStepAttachPd || gStep == kStepQueryCapabilities)) {
        IOLog("QP_SSC_RPC smmu_fault fsr=0x%x glb=0x%x\n", rd(gSmmu, gBankOffset + 0x58u), rd(gSmmu, 0x48u));
        if (gAttempt < 3u) {
            clock_interval_to_deadline(1500, kMillisecondScale, &gRpcDeadline);
            return;
        }
        if (gStep == kStepQueryCapabilities) {
            invokeAttach();
            return;
        }
    }
    if (result) return;
    __asm__ volatile("dsb sy" ::: "memory");

    switch (gStep) {
    case kStepQueryCapabilities: {
        uint32_t attr = 0;
        memcpy(&attr, gPage + 896 + 4u * 133u, 4);
        gNamedAttach = (attr != 0);
        invokeAttach();
        break;
    }
    case kStepAttachPd:
        gStep = kStepInitListener;
        sendSensorCall(gStep, 3u, 3u << 24);
        break;
    case kStepInitListener: {
        static const char module[] = "adsp_default_listener";
        const uint32_t sizes[] = {8u, sizeof(module), 8u, 128u};
        listenerBuffers(sizes);
        const uint32_t input[] = {sizeof(module), 128u};
        memcpy(gPage + 768, input, sizeof(input));
        memcpy(gPage + 896, module, sizeof(module));
        gStep = kStepOpenDefaultListener;
        sendSensorCall(gStep, 0u, 0x00020200u);
        break;
    }
    case kStepOpenDefaultListener: {
        uint32_t status = 0;
        memcpy(&gDefaultHandle, gPage + 1024, 4);
        memcpy(&status, gPage + 1028, 4);
        if (status || !gDefaultHandle) {
            IOLog("QP_SSC_RPC listener_open err=%u h=0x%x\n", status, gDefaultHandle);
            return;
        }
        gStep = kStepRegisterListener;
        sendSensorCall(gStep, gDefaultHandle, 0u);
        break;
    }
    case kStepRegisterListener: {
        memset(gPage + 4096, 0, kRpcPages * 4096u - 4096u);
        const uint32_t sizes[] = {16u, 0u, 16u, kReverseCap};
        listenerBuffers(sizes, 4u, true);
        const uint32_t input[] = {0u, UINT32_MAX, 0u, kReverseCap};
        memcpy(gPage + 768, input, sizeof(input));
        gStep = kStepWaitForRequest;
        sendSensorCall(gStep, 3u, 0x04020200u);
        break;
    }
    case kStepWaitForRequest: {
        uint32_t h[4];
        memcpy(h, gPage + 1024, sizeof(h));
        unsigned used = 0;
        memset(gPage + 4096, 0, kReverseCap);
        const int rc = (h[3] > kReverseCap) ? 14
            : dispatchSensorRequest(h[1], h[2], gPage + 16384, h[3], gPage + 4096, kReverseCap, &used);
        gLastReverseSc = h[2];
        gLastReverseStatus = rc;
        clock_interval_to_deadline(1000, kMillisecondScale, &gReverseLogDeadline);
        static uint32_t failedMethods = 0;
        const unsigned method = (h[2] >> 24) & 31u;
        const bool firstFail = rc && !(failedMethods & (1u << method));
        if (firstFail) failedMethods |= 1u << method;
        if (++gReverseCalls <= 6u || firstFail || (gReverseCalls % 512u) == 0) {
            IOLog("QP_SSC_RPC req=#%u sc=0x%x rc=%d\n", gReverseCalls, h[2], rc);
        }
        const uint32_t sizes[] = {16u, used, 16u, kReverseCap};
        listenerBuffers(sizes, 4u, true);
        const uint32_t input[] = {h[0], (uint32_t)rc, used, kReverseCap};
        memcpy(gPage + 768, input, sizeof(input));
        sendSensorCall(gStep, 3u, 0x04020200u);
        break;
    }
    }
}

} // namespace

extern "C" void qcom_sensor_rpc_register(void) {
    if (gChannel || !qcom_adsp_channel) return;
    static const QcomAdspClient client = {rpcState, rpcReceive};
    gChannel = qcom_adsp_channel("fastrpcglink-apps-dsp", 100u, 8u, 1, &client, nullptr);
    if (!gChannel) IOLog("QP_SSC_RPC channel_alloc_failed\n");
}

extern "C" void qcom_sensor_rpc_start(void) {
    if (!gChannel) return;
    const int rc = prepareSensorRpc();
    gRpcReady = (rc == 0);
    if (rc) IOLog("QP_SSC_RPC smmu_err=%d\n", rc);
}

extern "C" bool qcom_sensor_rpc_tick(void) {
    if (gReverseLogDeadline && mach_absolute_time() >= gReverseLogDeadline) {
        IOLog("QP_SSC_REG requests=%u files=%u last_sc=0x%x rc=%d reg_files=%u\n",
              gReverseCalls, gFileAttempts, gLastReverseSc, gLastReverseStatus, gRegCount);
        gReverseLogDeadline = 0;
    }
    if (gRpcDeadline && mach_absolute_time() >= gRpcDeadline) {
        if (!gAttempt && qcom_fw_open) {
            static unsigned checks = 0;
            void *file = nullptr;
            uint64_t size = 0;
            const int rc = qcom_fw_open("/private/var/ngpu/sensors/vendor/etc/sensors/sns_reg_config", &file, &size);
            if (file && qcom_fw_close) qcom_fw_close(file);
            if (rc) {
                if (++checks == 1u || (checks % 20u) == 0u) {
                    IOLog("QP_SSC_RPC waiting_for_sensors rc=%d try=%u\n", rc, checks);
                }
                clock_interval_to_deadline(1000, kMillisecondScale, &gRpcDeadline);
                return true;
            }
        }
        gRpcDeadline = 0;
        ++gAttempt;
        if (gStep == kStepAttachPd) {
            invokeAttach();
        } else {
            const uint32_t sizes[] = {4u, 255u * 4u};
            listenerBuffers(sizes, 2u);
            const uint32_t count = 255u;
            memcpy(gPage + 768, &count, 4);
            gRpcSent = !sendSensorCall(kStepQueryCapabilities, 2u, 0x10100u);
        }
    }
    return gRpcDeadline != 0 || gReverseLogDeadline != 0;
}
