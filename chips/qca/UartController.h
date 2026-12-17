#pragma once
#include "RadioBackend.h"
#include "qbt.h"
struct QcaHci {
    using Handle = struct qbt *;
    static constexpr bool standardHostOnly = true;
    static int start(Handle h,const uint8_t *addr) { return qbt_boot(h,3200000,addr); }
};
using WirelessHci = HciController<QcaHci>;
