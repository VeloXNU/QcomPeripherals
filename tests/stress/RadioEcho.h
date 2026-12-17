#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// Windows sends a little-endian sequence, a 108-byte ramp and a fresh
// 16-byte token. Only a complete, current read may generate an echo.
static inline int radio_echo(const uint8_t *value, size_t length, uint32_t sequence,
                             uint8_t out[20]) {
    if (!value || length != 128) return 0;
    for (unsigned i=0; i<4; ++i)
        if (value[i] != (uint8_t)(sequence >> (8*i))) return 0;
    for (unsigned i=0; i<108; ++i)
        if (value[4+i] != i) return 0;
    memcpy(out, value, 4);
    memcpy(out+4, value+112, 16);
    return 1;
}
