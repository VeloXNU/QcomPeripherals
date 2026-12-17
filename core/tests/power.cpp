#include "RadioPower.h"
#include <cassert>
int main(){
    RadioPower p{};
    int starts=0, stops=0, err=0;
    auto set=[&](unsigned r,bool on){
        return p.set(r,on,[&](bool first,unsigned){starts+=first;return err;},
                          [&](){++stops;return err;});
    };
    assert(set(2,true)<0 && !p.owners());
    err=7;
    assert(set(0,true)==7 && !p.owners() && stops==1);
    err=0;
    assert(!set(1,true) && !set(1,true) && starts==2);
    err=3;
    assert(set(0,true)==3 && p.owners()==2 && stops==1);
    err=0;
    assert(!set(0,true) && !set(1,false) && stops==1);
    err=4;
    assert(set(0,false)==4 && p.owners()==1);
    err=0;
    assert(!set(0,false) && !p.owners() && stops==3);
    p.publish(0,true); p.publish(1,true); p.publish(1,false);
    assert(p.owners()==1);
}
