// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
// qvanise / SM8650: single QUPv3 I2C hub SE3 engine at 0x98c000 hosting 4x AW882xx (0x34..0x37).
// gcc-pineapple.c: gcc_qupv3_i2c_s_ahb_clk (0x52008 bit 7, halt 0x23000), core_clk (bit 8, halt 0x23004), s3_clk (bit 13, halt 0x17058, rcg 0x1705c).
constexpr uint64_t kSe[2] = {0x0098c000ULL, 0ULL};
constexpr uint32_t kVote1 = 0x52008, kVote1Bits = (1u << 7) | (1u << 8) | (1u << 13);
constexpr uint32_t kVote2 = 0x52010, kVote2Bits = 0u;
constexpr uint32_t kS3Rcg = 0x1705c;
// TLMM pins: Primary I2S/TDM (gpio126..129, func 1, 8 mA) and QUP hub I2C SE3 (gpio70..71, func 1, pull-up).
constexpr unsigned kI2sPins[] = {126, 127, 128, 129}, kI2cPins[] = {70, 71};
constexpr uint16_t kStreams[] = {0x1001, 0x1081, 0x1061};
constexpr uint64_t kLowBuffer = 0xd0000000ULL;
