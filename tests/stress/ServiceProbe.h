#pragma once
#include <stddef.h>
#include <stdint.h>

// Count only complete advertising reports carrying this run's public service.
// No address, payload or scan record leaves the packet callback.
struct service_probe {
    unsigned complete, lists, matched, connectable, fragmented, malformed;
};

static inline int service_list_contains(const uint8_t *data, size_t size,
                                        const uint8_t target[16], unsigned *lists) {
    int match = 0;
    while (size) {
        unsigned length = *data++;
        --size;
        if (!length) break;
        if (length > size) return -1;
        if (data[0] == 6 || data[0] == 7) {
            if ((length-1) % 16) return -1;
            ++*lists;
            for (unsigned offset=1; offset<length; offset+=16)
                if (!__builtin_memcmp(data+offset, target, 16)) match = 1;
        }
        data += length;
        size -= length;
    }
    return match;
}

static inline void service_observe(struct service_probe *stats, const uint8_t target[16],
                                   const uint8_t *e, size_t n) {
    if (n < 3 || e[0] != 0x3e || (e[2] != 2 && e[2] != 13)) return;
    if (n < 4 || e[1] != n-2 || !e[3]) { ++stats->malformed; return; }
    const int extended = e[2] == 13;
    const size_t header = extended ? 24 : 9;
    unsigned count = e[3];
    e += 4; n -= 4;
    struct service_probe add = {0};
    while (count--) {
        if (n < header) { ++stats->malformed; return; }
        size_t length = e[header-1], record = header + length + !extended;
        if (record > n) { ++stats->malformed; return; }
        if (extended && (e[0] & 0x60)) ++add.fragmented;
        else {
            int match = service_list_contains(e+header,length,target,&add.lists);
            if (match < 0) ++add.malformed;
            else {
                ++add.complete;
                if (match) {
                    ++add.matched;
                    if (extended ? (e[0] & 1) : (e[0] <= 1)) ++add.connectable;
                }
            }
        }
        n -= record;
        e += record;
    }
    if (n) { ++stats->malformed; return; }
    stats->complete += add.complete;
    stats->lists += add.lists;
    stats->matched += add.matched;
    stats->connectable += add.connectable;
    stats->fragmented += add.fragmented;
    stats->malformed += add.malformed;
}
