#include "../../kernel/AudioClock.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    assert(qp_ticks_q32(625,12,48000) == (UINT64_C(400)<<32));
    assert(qp_ticks_q32(125,3,48000) == (UINT64_C(500)<<32));
    assert(!qp_ticks_q32(0,3,48000));
    assert(!qp_ticks_q32(1,0,48000));
    assert(!qp_ticks_q32(1,1,0));
    for (unsigned i=1; i<=1000; ++i) {
        uint32_t n=625*i, d=12+i, rate=i%2 ? 44100 : 48000;
        assert(qp_ticks_q32(n,d,rate) == (((__uint128_t)1000000000*d<<32)/((uint64_t)n*rate)));
        uint64_t ns=UINT64_C(86400000000000)*i+100003;
        assert(qp_elapsed_frames(ns,rate) == (__uint128_t)ns*rate/1000000000);
    }
    puts("PASS audio clock: 2005 checks");
}
