// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once

// The station shares a sweep with the supplicant and supplies no request ID.
// Drain the old callback before reusing its slot. A delayed cache response
// and a radio sweep can drain independently, but only one owns the UI event.
class ScanCompletion {
public:
    enum Source : unsigned { Cache = 1, Radio = 2 };
    enum Result { Start, Merged, Busy };

    bool pending() const { return __atomic_load_n(&state, __ATOMIC_ACQUIRE) != 0; }

    Result begin(Source source, bool idleOnly = false) {
        unsigned old = __atomic_load_n(&state, __ATOMIC_ACQUIRE);
        for (;;) {
            if (idleOnly && old) return Busy;
            if (old & notify(Radio)) return Merged;
            if (old & source) return old & notify(source) ? Merged : Busy;
            // A real scan supersedes any pending cached answer.
            unsigned next = (old & (Radio | Cache)) | source | notify(source);
            if (__atomic_compare_exchange_n(&state, &old, next, false,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                return Start;
        }
    }

    void abort() {
        __atomic_fetch_and(&state, Radio | Cache, __ATOMIC_ACQ_REL);
    }

    bool complete(Source source) {
        unsigned mask = source | notify(source);
        return (__atomic_fetch_and(&state, ~mask, __ATOMIC_ACQ_REL) & notify(source)) != 0;
    }

private:
    static constexpr unsigned notify(Source source) { return source << 2; }
    unsigned state = 0;
};
