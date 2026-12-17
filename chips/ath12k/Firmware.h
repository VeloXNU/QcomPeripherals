// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace ath12k {
enum class Image : uint32_t { Amss = 2, M3 = 3, DualMac = 4 };
struct View {
    const uint8_t *data;
    size_t size;
};
inline uint32_t little32(const uint8_t *p) {
    return p[0] | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
// API 2 keeps tagged images in a single boot-lifetime buffer. The original
// container is also needed by the Linux driver for the features and dual MAC.
inline View image(View file, Image wanted) {
    constexpr char magic[] = "QCOM-ATH12K-FW";
    if (!file.data || file.size < 16 || __builtin_memcmp(file.data, magic, sizeof magic))
        return {};
    View match{};
    for (size_t pos = 16; pos < file.size;) {
        if (file.size - pos < 8) return {};
        uint32_t type = little32(file.data + pos);
        size_t size = little32(file.data + pos + 4);
        pos += 8;
        size_t padding = (4 - (size & 3)) & 3;
        if (size > file.size - pos || padding > file.size - pos - size) return {};
        if (type == uint32_t(wanted)) {
            if (match.data || !size) return {};
            match = {file.data + pos, size};
        }
        pos += size + padding;
    }
    return match;
}
}
