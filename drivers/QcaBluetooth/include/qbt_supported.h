/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef QBT_SUPPORTED_H
#define QBT_SUPPORTED_H
#include <stdint.h>
#include <stddef.h>

enum qbt_support { QBT_UNKNOWN, QBT_ABSENT, QBT_PRESENT };

/* A descriptor stores a byte index in its upper byte and a mask below. */
static inline enum qbt_support qbt_support_bit(const uint8_t *map, size_t size, uint16_t bit)
{
    unsigned index = bit >> 8;
    uint8_t mask = (uint8_t)bit;
    if (!map || index >= size || !mask) return QBT_UNKNOWN;
    return (map[index] & mask) ? QBT_PRESENT : QBT_ABSENT;
}

/* Standard HCI command support bits, independent of product and OS. */
enum qbt_setup_command {
    QBT_HOST_FLOW_CONTROL = 0x0c31,
    QBT_HOST_BUFFER_SIZE = 0x0c33,
    QBT_ERRONEOUS_DATA_REPORTING = 0x0c5b,
};
static inline uint16_t qbt_setup_bit(uint16_t opcode)
{
    switch (opcode) {
    case QBT_HOST_FLOW_CONTROL: return 0x0a20;
    case QBT_HOST_BUFFER_SIZE: return 0x0a40;
    case QBT_ERRONEOUS_DATA_REPORTING: return 0x1208;
    default: return 0;
    }
}
#endif
