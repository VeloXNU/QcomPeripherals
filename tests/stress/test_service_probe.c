#include "ServiceProbe.h"
#include <assert.h>
#include <string.h>

int main(void) {
    const uint8_t target[16] = {15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0};
    struct service_probe s = {0};
    uint8_t event[4+24+18] = {0x3e,44,13,1,1};
    event[27]=18;
    event[28]=17;
    event[29]=7;
    memcpy(event+30,target,16);
    service_observe(&s,target,event,sizeof event);
    assert(s.complete==1 && s.lists==1 && s.matched==1 && s.connectable==1);
    event[4]=0x21;
    service_observe(&s,target,event,sizeof event);
    assert(s.fragmented==1 && s.matched==1);
    event[4]=0;
    event[29]=0xff;
    service_observe(&s,target,event,sizeof event);
    assert(s.matched==1 && s.complete==2);
    event[29]=6;
    event[30]^=1;
    service_observe(&s,target,event,sizeof event);
    assert(s.matched==1 && s.complete==3);
    event[30]^=1;
    event[3]=2;
    service_observe(&s,target,event,sizeof event);
    assert(s.malformed==1 && s.matched==1);
    event[3]=1;
    for (unsigned i=3;i<sizeof event;++i) {
        event[1]=i-2;
        service_observe(&s,target,event,i);
        assert(s.matched==1);
    }
    uint8_t legacy[4+10+10+18] = {0x3e,40,2,2};
    legacy[14]=4;
    legacy[22]=18;
    memcpy(legacy+23,event+28,18);
    service_observe(&s,target,legacy,sizeof legacy);
    assert(s.matched==2 && s.connectable==1 && s.complete==5);
    return 0;
}
