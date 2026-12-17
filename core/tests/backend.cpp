#include "../../chips/wcn7850/Identity.h"
static_assert(WirelessChip::matches(0x110717cb),"WCN7850");
static_assert(!WirelessChip::matches(0xffffffff),"absent endpoint");
#include "RadioBackend.h"
#include <cassert>
struct Fake {
    using Handle = int *;
    static int scan(const uint8_t *,size_t,const uint32_t *f,size_t n){return n==1 && f[0]==5180 ? 1:0;}
    static int join(const uint8_t *,size_t,const uint8_t *,const char *,size_t){return 42;}
    static int start(Handle h,const uint8_t *){return *h;}
    static void power(bool){}
    static void disconnect(){}
};
int main(){
    using S=Station<Fake>;
    uint32_t freq=5180;
    uint8_t ssid[]={1,2,0,3};
    assert(S::scan(nullptr,0,&freq,1)==1);
    assert(S::scan(nullptr,0,nullptr,1)<0);
    assert(S::scan(nullptr,1)<0);
    assert(S::join(ssid,4,nullptr,nullptr,0)==42);
    assert(S::join(ssid,33,nullptr,nullptr,0)<0);
    assert(S::join(ssid,4,nullptr,nullptr,1)<0);
    int h=7;
    uint8_t addr[6]={};
    assert(HciController<Fake>::start(&h,addr)==7);
    assert(HciController<Fake>::start(nullptr,addr)<0);
}
