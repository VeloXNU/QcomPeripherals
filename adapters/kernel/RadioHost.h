// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <stdint.h>
// The host owns TLMM dispatch and the RPMh lease shared with the GPU.
// Bind its existing ABI without importing the implementation into the driver.
extern "C" {
int radioQualifyRails(int (*)()) __asm__("_nt01_wifi_qualify_rails");
int radioIrqEnable(uint32_t,int) __asm__("_nt01_tlmm_set_irq_enabled");
int radioIrqTrigger(uint32_t,uint32_t,int) __asm__("_nt01_tlmm_set_irq_trigger");
int radioRegisterIrq(uint32_t,uint32_t,uint32_t,void (*)(uint32_t,void *),void *) __asm__("_nt01_tlmm_register_irq");
}
constexpr unsigned fallingEdge=4, maskOnDispatch=1;
#define QW_BOOT_WIFI "nt01-wifi"
#ifdef KERNEL
#include <pexpert/pexpert.h>
inline bool bluetoothRequested() {
    unsigned enabled = 0;
    if (PE_parse_boot_argn("bluetooth", &enabled, sizeof(enabled))) return enabled != 0;
    return PE_parse_boot_argn("-bt", &enabled, sizeof(enabled));
}
#endif
