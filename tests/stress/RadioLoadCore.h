#pragma once
#include "RadioEcho.h"
// A finite, synthetic load. Use the ordinary CoreBluetooth central API.
#import <Foundation/Foundation.h>
#import <CoreBluetooth/CoreBluetooth.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <stdatomic.h>
#include <time.h>

static char *host, *session;
static int ble;
static CBUUID *serviceID, *valueID;
static atomic_uint cycles, failures, drops, stage, phase, reads;
#ifdef RADIO_QUEUE_PROBE
static atomic_uint probes, authorizationReplies, snapshots, delegateTicks, mainTicks, callbacks;
#endif
static unsigned verified, errors, serial;
static unsigned char reference[65536];

static double now(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9; }

static int request(const char *path, unsigned expected) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int result = -1, yes = 1;
    struct sockaddr_in addr = {.sin_len=sizeof addr, .sin_family=AF_INET, .sin_port=htons(48761)};
    struct timeval timeout = {4,0};
    char header[1024];
    unsigned char block[65536];
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) goto done;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
    fcntl(fd, F_SETFL, O_NONBLOCK);
    if (connect(fd, (struct sockaddr *)&addr, sizeof addr) < 0) {
        struct pollfd pfd = {fd, POLLOUT, 0};
        if (errno != EINPROGRESS || poll(&pfd, 1, 1800) <= 0) goto done;
        int err = 0;
        socklen_t len = sizeof err;
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) || err) goto done;
    }
    fcntl(fd, F_SETFL, 0);
    int count = snprintf(header, sizeof header,
        "GET /%s/%s HTTP/1.1\r\nHost: %s:48761\r\nConnection: close\r\n\r\n",session,path,host);
    if (count <= 0 || count >= (int)sizeof header || send(fd,header,count,0)!=count) goto done;
    unsigned used=0;
    double end=now()+12;
    while (used < sizeof header-1) {
        if (recv(fd,header+used,1,0)!=1) goto done;
        if (++used>=4 && !memcmp(header+used-4,"\r\n\r\n",4)) break;
    }
    header[used]=0;
    if (strncmp(header,"HTTP/1.1 200 ",13) || !strstr(header,"\r\n\r\n")) goto done;
    unsigned offset=0;
    while (offset<expected) {
        if (now()>end) goto done;
        unsigned pos = offset % sizeof block;
        ssize_t n = recv(fd,block,sizeof block-pos,0);
        if (n <= 0) goto done;
        if (memcmp(block,reference+pos,n)) { result=-2; goto done; }
        offset += (unsigned)n;
    }
    if (recv(fd,block,1,0)==0) result=0;
done:
    close(fd);
    return result;
}

static int report(unsigned elapsed) {
    char path[160];
    snprintf(path,sizeof path,"status/%u-%u-%u-%u-%u-%u-%u-%u-%u",atomic_load(&phase)+10*ble,
             elapsed,verified,errors,atomic_load(&stage),atomic_load(&reads),
             atomic_load(&cycles),atomic_load(&failures),atomic_load(&drops));
#ifdef RADIO_QUEUE_PROBE
    if (ble && phase==3) {
        size_t used=strlen(path);
        unsigned complete=snapshots, authorized=authorizationReplies;
        snprintf(path+used,sizeof path-used,"-%u-%u-%u-%u-%u-%u",
                 atomic_load(&probes),authorized,complete,atomic_load(&delegateTicks),
                 atomic_load(&mainTicks),atomic_load(&callbacks));
    }
#endif
    return request(path,0);
}

@interface RadioLoad : NSObject <CBCentralManagerDelegate, CBPeripheralDelegate>
@property(nonatomic,strong) CBCentralManager *manager;
@property(nonatomic,strong) dispatch_queue_t callbackQueue;
@property(atomic,strong) CBPeripheral *peer;
@property(nonatomic,strong) CBCharacteristic *value;
@property(nonatomic) BOOL scanRequested;
@property(nonatomic) BOOL retired;
@end
@implementation RadioLoad
- (void)start {
    stage=1;
    dispatch_queue_t queue=dispatch_queue_create("org.unixnu.radio.central", DISPATCH_QUEUE_SERIAL);
    self.callbackQueue=queue;
    self.manager=[[CBCentralManager alloc] initWithDelegate:self queue:queue];
    unsigned initializing=1;
    atomic_compare_exchange_strong(&stage,&initializing,self.manager ? 2u : 3u);
#ifdef RADIO_QUEUE_PROBE
    // Single-use process. Poll independently of both queues under observation.
    queue=dispatch_queue_create("org.unixnu.radio.probe", DISPATCH_QUEUE_SERIAL);
#endif
    if (self.manager) dispatch_async(queue, ^{ [self observeStartup:queue remaining:30]; });
}
// Called on the measurement worker, never from the delegate queue.
- (void)finish {
    phase=4;
    dispatch_sync(self.callbackQueue, ^{
        self.retired=YES;
        self.scanRequested=NO;
        self.manager.delegate=nil;
        [self.manager stopScan];
        CBPeripheral *p=self.peer;
        p.delegate=nil;
        if (p) [self.manager cancelPeripheralConnection:p];
        self.peer=nil;
        self.value=nil;
        self.manager=nil;
    });
}
- (void)observeStartup:(dispatch_queue_t)queue remaining:(unsigned)remaining {
    if (!self.manager || phase>=4) return;
    unsigned before=atomic_load(&stage);
    if (before!=2 && before<100) return;
#ifdef RADIO_QUEUE_PROBE
    ++probes;
    dispatch_async(self.callbackQueue, ^{ ++delegateTicks; });
    dispatch_async(dispatch_get_main_queue(), ^{ ++mainTicks; });
#endif
    unsigned authorization=(unsigned)CBManager.authorization;
#ifdef RADIO_QUEUE_PROBE
    ++authorizationReplies;
#endif
    unsigned snapshot=100+10*authorization+(unsigned)self.manager.state;
#ifdef RADIO_QUEUE_PROBE
    ++snapshots;
#endif
    if (atomic_compare_exchange_strong(&stage,&before,snapshot) && remaining)
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3*NSEC_PER_SEC), queue, ^{
            [self observeStartup:queue remaining:remaining-1];
        });
}
// Delegate queue owns discovery, peer selection and teardown.
- (void)scanIfReady:(CBCentralManager *)m {
    unsigned current=atomic_load(&phase);
    if (self.retired || current<2 || current>=4 || self.peer || self.scanRequested ||
        m.state!=CBManagerStatePoweredOn) return;
    self.scanRequested=YES;
    [m scanForPeripheralsWithServices:@[serviceID] options:nil];
}
- (void)beginDiscovery {
    dispatch_async(self.callbackQueue, ^{ [self scanIfReady:self.manager]; });
}
- (void)centralManagerDidUpdateState:(CBCentralManager *)m {
    if (self.retired || phase>=4) return;
#ifdef RADIO_QUEUE_PROBE
    ++callbacks;
#endif
    CBManagerState state=m.state;
    if (state!=CBManagerStatePoweredOn) {
        self.scanRequested=NO;
        if (self.peer) {
            ++drops;
            self.peer.delegate=nil;
            self.peer=nil;
            self.value=nil;
        }
    }
    if (!self.peer) stage=10+(unsigned)state;
    [self scanIfReady:m];
}
- (void)centralManager:(CBCentralManager *)m didDiscoverPeripheral:(CBPeripheral *)p
    advertisementData:(NSDictionary *)info RSSI:(NSNumber *)rssi {
    if (phase<2 || phase>=4 || self.peer || !self.scanRequested ||
        m.state!=CBManagerStatePoweredOn) return;
    self.scanRequested=NO;
    self.peer=p; p.delegate=self; stage=20;
    [m stopScan]; [m connectPeripheral:p options:nil];
}
- (void)centralManager:(CBCentralManager *)m didConnectPeripheral:(CBPeripheral *)p {
    if (phase>=4 || p!=self.peer) return;
    stage=21; [p discoverServices:@[serviceID]];
}
- (void)centralManager:(CBCentralManager *)m didFailToConnectPeripheral:(CBPeripheral *)p error:(NSError *)e {
    if (phase>=4 || p!=self.peer) return;
    ++failures; stage=31; p.delegate=nil; self.peer=nil;
    [self scanIfReady:m];
}
- (void)centralManager:(CBCentralManager *)m didDisconnectPeripheral:(CBPeripheral *)p error:(NSError *)e {
    if (phase>=4 || p!=self.peer) return;
    ++drops; p.delegate=nil; self.value=nil; self.peer=nil; stage=32;
    [self scanIfReady:m];
}
- (void)peripheral:(CBPeripheral *)p didDiscoverServices:(NSError *)e {
    if (phase>=4 || p!=self.peer) return;
    if (e || !p.services.count) { stage=33; ++failures; return; }
    stage=22;
    for (CBService *s in p.services)
        if ([s.UUID isEqual:serviceID]) [p discoverCharacteristics:@[valueID] forService:s];
}
- (void)peripheral:(CBPeripheral *)p didDiscoverCharacteristicsForService:(CBService *)s error:(NSError *)e {
    if (phase>=4 || p!=self.peer) return;
    for (CBCharacteristic *v in s.characteristics)
        if ([v.UUID isEqual:valueID]) { self.value=v; stage=23; [p readValueForCharacteristic:v]; return; }
    stage=34; ++failures;
}
- (void)peripheral:(CBPeripheral *)p didUpdateValueForCharacteristic:(CBCharacteristic *)v error:(NSError *)e {
    if (phase>=4 || p!=self.peer) return;
    NSData *data=v.value;
    uint8_t bytes[20];
    if (e || !radio_echo(data.bytes, data.length, atomic_load(&cycles), bytes)) {
        stage=35; ++failures; return;
    }
    ++reads;
    [p writeValue:[NSData dataWithBytes:bytes length:20] forCharacteristic:v type:CBCharacteristicWriteWithResponse];
}
- (void)peripheral:(CBPeripheral *)p didWriteValueForCharacteristic:(CBCharacteristic *)v error:(NSError *)e {
    if (phase>=4 || p!=self.peer) return;
    if (e) { stage=36; ++failures; return; }
    ++cycles; stage=24;
    if (phase<4) [p readValueForCharacteristic:v];
}
@end

static void runPhases(BOOL download, void (^beginBLE)(void), void (^sample)(unsigned)) {
    for (unsigned test=1;test<=3;test++) {
        phase=test;
        if (test==2) beginBLE();
        double start=now(), last=start;
        sample(0);
        while (now()-start<(test==3 ? 52 : 24)) {
            if (test==2 || !download) usleep(200000);
            else {
                char path[80];
                snprintf(path,sizeof path,"data/%u-%u",test,++serial);
                if (request(path,8388608)==0) ++verified;
                else { ++errors; usleep(250000); }
            }
            if (now()-last>=3) {
                last=now();
                sample((unsigned)((last-start)*1000));
            }
        }
        sample((unsigned)((now()-start)*1000));
    }
}
