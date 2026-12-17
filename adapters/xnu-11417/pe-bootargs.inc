// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "BootArgsCodec.h"

static char g_qp_bootargs[NT01_BOOTARGS_MAX_EXPANDED];
static char *g_qp_bootargs_ptr;
static int g_qp_bootargs_done;
static const char __attribute__((used)) g_qp_bootargs_marker[] = "QP_BOOTARGS_ZBA1";

char *
PE_boot_args(void)
{
	boot_args *ba = (boot_args *)PE_state.bootArgs;
	if (!ba) {
		return NULL;
	}
	char *raw = (char *)ba->CommandLine;
	if (__atomic_load_n(&g_qp_bootargs_done, __ATOMIC_ACQUIRE) == 2) {
		return g_qp_bootargs_ptr ? g_qp_bootargs_ptr : raw;
	}
	if (!raw || raw[0] == '\0') {
		return raw;
	}
	if (__atomic_exchange_n(&g_qp_bootargs_done, 1, __ATOMIC_ACQ_REL) == 0) {
		size_t elen = 0;
		int rc = nt01_bootargs_expand(raw, g_qp_bootargs, sizeof(g_qp_bootargs), &elen);
		g_qp_bootargs_ptr = (rc == NT01_ZBA_EXPANDED) ? g_qp_bootargs : NULL;
		__atomic_store_n(&g_qp_bootargs_done, 2, __ATOMIC_RELEASE);
	}
	if (__atomic_load_n(&g_qp_bootargs_done, __ATOMIC_ACQUIRE) == 2 && g_qp_bootargs_ptr) {
		return g_qp_bootargs_ptr;
	}
	return raw;
}
