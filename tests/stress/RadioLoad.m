#define RADIO_QUEUE_PROBE 1
#import "RadioLoadCore.h"

#include <ifaddrs.h>
#include <net/if.h>

static atomic_uint leases;
static atomic_bool online;

static void watchAddress(void) {
    struct ifaddrs *list=NULL;
    if (getifaddrs(&list)) return;
    BOOL up=NO;
    for (struct ifaddrs *it=list;it;it=it->ifa_next) {
        if (!it->ifa_addr || it->ifa_addr->sa_family!=AF_INET ||
            !(it->ifa_flags & IFF_UP) || strcmp(it->ifa_name,"en0")) continue;
        uint32_t ip=ntohl(((struct sockaddr_in *)it->ifa_addr)->sin_addr.s_addr);
        if (ip && (ip >> 16)!=0xa9fe) { up=YES; break; }
    }
    freeifaddrs(list);
    if (up && !online) ++leases;
    online=up;
}

// One boot, timed network interruptions. Only fully checked blocks count.
static void runReconnect(RadioLoad *radio) {
    phase=3;
    if (ble) dispatch_async(dispatch_get_main_queue(), ^{ [radio start]; });
    else dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0), ^{
        while (phase==3) { watchAddress(); usleep(250000); }
    });
    double start=now(), last=-1;
    unsigned corrupt=0;
    while (now()-start<137) {
        if (ble || !online) usleep(200000);
        else {
            unsigned epoch=leases;
            char path[96];
            snprintf(path,sizeof path,"data/5-%u-%u",epoch,++serial);
            int rc=request(path,8388608);
            if (!rc && epoch==leases && online) ++verified;
            else { ++errors; if (rc==-2) ++corrupt; usleep(200000); }
        }
        if ((ble || online) && now()-last>=1) {
            last=now();
            if (ble) report((unsigned)((last-start)*1000));
            else {
                char path[128];
                snprintf(path,sizeof path,"status/5-%u-%u-%u-%u-%u",
                         (unsigned)((last-start)*1000),atomic_load(&leases),verified,errors,corrupt);
                request(path,0);
            }
        }
    }
    phase=4;
    if (ble) report(0);
    else {
        char path[128];
        snprintf(path,sizeof path,"status/6-%u-%u-%u-%u-%u",
                 (unsigned)((now()-start)*1000),atomic_load(&leases),verified,errors,corrupt);
        request(path,0);
    }
}

int main(int argc, char **argv) {
    if (argc!=5 && (argc!=6 || strcmp(argv[5],"reconnect"))) return 2;
    @autoreleasepool {
        host=argv[1]; session=argv[2];
        serviceID=[CBUUID UUIDWithString:@(argv[2])];
        valueID=[CBUUID UUIDWithString:@(argv[3])];
        for (unsigned i=0;i<sizeof reference;i++) reference[i]=(unsigned char)i;
        ble=atoi(argv[4])!=0;
        static RadioLoad *radio;
        radio=[RadioLoad new];
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0), ^{
            double deadline=now()+125;
            while (report(0)) { if (now()>deadline) exit(3); sleep(2); }
            if (argc==6) { runReconnect(radio); exit(0); }
            runPhases(!ble, ^{ if (ble) dispatch_async(dispatch_get_main_queue(), ^{ [radio start]; }); },
                      ^(unsigned ms){ report(ms); });
            phase=4; report(0); exit(0);
        });
        NSRunLoop *runLoop=[NSRunLoop mainRunLoop];
        [runLoop addPort:[NSMachPort port] forMode:NSDefaultRunLoopMode];
        [runLoop run];
    }
}
