// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
// Caller serializes transitions. One vote per radio. A failed final release
// retains the vote so another owner cannot observe a false power-off.
struct RadioPower {
    unsigned votes;
    unsigned owners() const { return __atomic_load_n(&votes, __ATOMIC_ACQUIRE); }
    template<class Enable, class Disable>
    int set(unsigned radio, bool on, Enable enable, Disable disable) {
        if (radio >= 2) return -1;
        const unsigned bit = 1u << radio, before = owners();
        if (!!(before & bit) == on) return 0;
        if (on) {
            int rc = enable(before == 0, radio);
            if (rc) {
                if (!before) (void)disable();
                return rc;
            }
        } else if (before == bit) {
            int rc = disable();
            if (rc) return rc;
        }
        __atomic_store_n(&votes, on ? before | bit : before & ~bit, __ATOMIC_RELEASE);
        return 0;
    }
    // Runtime-held supplies are released only on board reset.
    void publish(unsigned radio, bool on) {
        if (radio >= 2) return;
        if (on) __atomic_fetch_or(&votes, 1u << radio, __ATOMIC_RELEASE);
        else __atomic_fetch_and(&votes, ~(1u << radio), __ATOMIC_RELEASE);
    }
};
