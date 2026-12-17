// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#define QP_SE_SIZE 0x4000ULL
#define QP_APPS_SMMU_SIZE 0xd0000ULL
#define QP_GCC_GPLL0_ENABLE 0x52020           // gcc-pineapple.ko: gcc_gpll0 enable_reg 0x52020, bit 0
#define QP_GCC_GPLL0_MODE 0x0
#define QP_CBCR_CLK_OFF (1u<<31)
#define QP_GPIO_STRIDE 0x1000
static inline uint32_t qp_tlmm_ctl(unsigned gpio) {return (uint32_t)gpio*QP_GPIO_STRIDE;}
