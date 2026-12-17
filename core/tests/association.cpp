#include <initializer_list>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstddef>
#include <memory>
#include "../../iokit/apple80211/Association.h"
int main(){
    auto find=[](const uint8_t *ssid,uint32_t n,const uint8_t *,bool &privacy) {
        privacy=true;
        return n==4 && !memcmp(ssid,"mock",4);
    };
    for(unsigned prefix: {12u,16u}) {
        uint8_t request[4096]={1};
        assoc_parameters a{},b{};
        a.ssid_length=4;
        memcpy(a.ssid,"mock",4);
        a.key_length=32;
        a.key_cipher=6;
        memcpy(request+prefix,&a,sizeof a);
        // Nonzero extension bytes, unaligned input, and an ASan boundary at n.
        memset(request+prefix+sizeof a,0xa5,sizeof request-prefix-sizeof a);
        for(size_t n=0;n<=sizeof request;++n){
            auto bytes=std::make_unique<uint8_t[]>(n+1);
            memcpy(bytes.get()+1,request,n);
            auto d=decodeAssociation(bytes.get()+1,n,b,find);
            if (n<prefix+sizeof a) assert(d.error!=AssocError::ok);
            else assert(d.error==AssocError::ok && unsigned(d.layout)==prefix);
        }
        assert(b.key_length==32 && b.key_cipher==6 && !memcmp(b.ssid,"mock",4));
        request[prefix+offsetof(assoc_parameters,key_length)]=0;
        assert(decodeAssociation(request,900,b,find).error==AssocError::invalidKey);
        request[prefix+offsetof(assoc_parameters,key_length)]=65;
        assert(decodeAssociation(request,900,b,find).error==AssocError::invalidKey);
        request[prefix+4]='z';
        assert(decodeAssociation(request,900,b,find).error==AssocError::noMatch);
        request[0]=2;
        assert(decodeAssociation(request,900,b,find).error==AssocError::version);
    }
    assoc_parameters dst{};
    uint8_t ambiguous[900]={1};
    ambiguous[12]=ambiguous[16]=4;
    auto any=[](const uint8_t *,unsigned,const uint8_t *,bool &){return true;};
    assert(decodeAssociation(ambiguous,900,dst,any).error==AssocError::ambiguous);
    assert(decodeAssociation(nullptr,900,dst,any).error==AssocError::truncated);
}
