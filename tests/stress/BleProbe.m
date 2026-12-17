// SPDX-License-Identifier: BSD-2-Clause-Patent
// Test-only CoreBluetooth readiness, advertising, discovery, and GATT probe.
#import <Foundation/Foundation.h>
#import <CoreBluetooth/CoreBluetooth.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static const char *g_host = NULL;
static const char *g_session = NULL;

extern NSString *const CBManagerIsPrivilegedDaemonKey;
extern NSString *const CBCentralManagerScanOptionIsPrivilegedDaemonKey;
extern NSString *const CBCentralManagerScanOptionActive;
extern NSString *const CBCentralManagerScanOptionRequiresActive;
extern NSString *const CBCentralManagerScanOptionUsecase;

static double mono_sec(void) {
    return (double)clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9;
}

static int send_http_get(const char *path) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int rc = -1, yes = 1;
    struct sockaddr_in addr = {
        .sin_len = sizeof(addr),
        .sin_family = AF_INET,
        .sin_port = htons(48761),
    };
    struct timeval tv = {4, 0};
    if (inet_pton(AF_INET, g_host, &addr.sin_addr) != 1) goto done;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    fcntl(fd, F_SETFL, O_NONBLOCK);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        struct pollfd pfd = {fd, POLLOUT, 0};
        if (errno != EINPROGRESS || poll(&pfd, 1, 1800) <= 0) goto done;
        int err = 0;
        socklen_t len = sizeof(err);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) || err) goto done;
    }
    fcntl(fd, F_SETFL, 0);
    char req[768];
    int n = snprintf(req, sizeof(req),
                     "GET /%s/%s HTTP/1.1\r\nHost: %s:48761\r\nConnection: close\r\n\r\n",
                     g_session, path, g_host);
    if (n <= 0 || n >= (int)sizeof(req) || send(fd, req, (size_t)n, 0) != n) goto done;
    char resp[256];
    ssize_t r = recv(fd, resp, sizeof(resp) - 1, 0);
    if (r > 0) {
        resp[r] = 0;
        if (!strncmp(resp, "HTTP/1.1 200 ", 13) || !strncmp(resp, "HTTP/1.0 200 ", 13)) rc = 0;
    }
done:
    close(fd);
    return rc;
}

@interface BleCandidate : NSObject
@property(nonatomic, strong) CBPeripheral *peripheral;
@property(nonatomic) NSInteger rssi;
@property(nonatomic) BOOL connectable;
@end
@implementation BleCandidate
@end

@interface BleProbe : NSObject <CBCentralManagerDelegate, CBPeripheralDelegate, CBPeripheralManagerDelegate>
@property(nonatomic, strong) dispatch_queue_t queue;
@property(nonatomic, strong) CBCentralManager *central;
@property(nonatomic, strong) CBPeripheralManager *peripheralManager;
@property(nonatomic, strong) CBUUID *serviceUUID;
@property(nonatomic, strong) CBUUID *charUUID;
@property(nonatomic, strong) NSMutableDictionary<NSUUID *, BleCandidate *> *candidates;
@property(nonatomic, strong) NSMutableArray<BleCandidate *> *connectOrder;
@property(nonatomic, strong) CBPeripheral *activePeer;
@property(nonatomic, strong) NSMutableArray<CBCharacteristic *> *pendingReads;
@property(nonatomic) BOOL scanStarted;
@property(nonatomic) BOOL connectPhaseStarted;
@property(nonatomic) BOOL advStarted;
@property(nonatomic) BOOL done;
@property(nonatomic) NSUInteger attemptToken;
@property(nonatomic) NSUInteger candidateIndex;
@property(nonatomic) double startTime;
// Snapshotted atomics for thread-safe HTTP telemetry
@property(nonatomic) int auth;
@property(nonatomic) int centralState;
@property(nonatomic) int periphState;
@property(nonatomic) unsigned stateCallbacks;
@property(nonatomic) unsigned periphCallbacks;
@property(nonatomic) int advOk;
@property(nonatomic) int advErr;
@property(nonatomic) unsigned discoveredCount;
@property(nonatomic) unsigned connectableCount;
@property(nonatomic) unsigned connectedCount;
@property(nonatomic) unsigned servicesCount;
@property(nonatomic) unsigned charsCount;
@property(nonatomic) unsigned gattReads;
@property(nonatomic) unsigned gattBytes;
@property(nonatomic) unsigned failures;
@end

@implementation BleProbe

- (instancetype)initWithSession:(NSString *)sessionStr {
    self = [super init];
    if (!self) return nil;
    _queue = dispatch_queue_create("org.unixnu.radio.bleprobe", DISPATCH_QUEUE_SERIAL);
    _serviceUUID = [CBUUID UUIDWithString:sessionStr];
    uuid_t u = {};
    if (!uuid_parse(sessionStr.UTF8String, u)) {
        u[15] ^= 1;
        char buf[37] = {};
        uuid_unparse_lower(u, buf);
        _charUUID = [CBUUID UUIDWithString:@(buf)];
    } else {
        _charUUID = _serviceUUID;
    }
    _candidates = [NSMutableDictionary new];
    _connectOrder = [NSMutableArray new];
    _pendingReads = [NSMutableArray new];
    _startTime = mono_sec();
    return self;
}

- (void)start {
    dispatch_async(self.queue, ^{
        self.startTime = mono_sec();
        NSDictionary *mgrOpts = @{CBManagerIsPrivilegedDaemonKey: @YES};
        self.central = [[CBCentralManager alloc] initWithDelegate:self queue:self.queue options:mgrOpts];
        self.peripheralManager = [[CBPeripheralManager alloc] initWithDelegate:self queue:self.queue options:mgrOpts];
        self.auth = (int)CBManager.authorization;
        self.centralState = (int)self.central.state;
        self.periphState = (int)self.peripheralManager.state;
        [self scheduleTick];
    });
}

- (void)scheduleTick {
    __weak typeof(self) weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), self.queue, ^{
        BleProbe *s = weakSelf;
        if (!s) return;
        s.auth = (int)CBManager.authorization;
        s.centralState = (int)s.central.state;
        s.periphState = (int)s.peripheralManager.state;
        double elapsed = mono_sec() - s.startTime;
        if (!s.done && elapsed >= 120.0) {
            [s finishProbe];
        }
        [s sendReportAsync];
        if (!s.done) {
            [s scheduleTick];
        } else {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), s.queue, ^{
                [s sendReportSync];
                exit(0);
            });
        }
    });
}

- (NSString *)buildReportPath {
    unsigned ms = (unsigned)((mono_sec() - self.startTime) * 1000.0);
    return [NSString stringWithFormat:
        @"probe?auth=%d&central=%d&cb=%u&periph=%d&pcb=%u&adv_ok=%d&adv_err=%d"
        "&disc=%u&connable=%u&conn=%u&svc=%u&chr=%u&reads=%u&bytes=%u&fails=%u&done=%d&t=%u",
        self.auth, self.centralState, self.stateCallbacks, self.periphState, self.periphCallbacks,
        self.advOk, self.advErr, self.discoveredCount, self.connectableCount, self.connectedCount,
        self.servicesCount, self.charsCount, self.gattReads, self.gattBytes, self.failures,
        self.done ? 1 : 0, ms];
}

- (void)sendReportSync {
    NSString *path = [self buildReportPath];
    send_http_get(path.UTF8String);
}

- (void)sendReportAsync {
    NSString *path = [self buildReportPath];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        send_http_get(path.UTF8String);
    });
}

- (void)finishProbe {
    if (self.done) return;
    self.done = YES;
    self.attemptToken++;
    if (self.activePeer && self.central) {
        self.activePeer.delegate = nil;
        [self.central cancelPeripheralConnection:self.activePeer];
        self.activePeer = nil;
    }
    if (self.central) [self.central stopScan];
    if (self.peripheralManager) [self.peripheralManager stopAdvertising];
    [self sendReportAsync];
}

#pragma mark - CBPeripheralManagerDelegate

- (void)peripheralManagerDidUpdateState:(CBPeripheralManager *)peripheral {
    self.periphCallbacks++;
    self.periphState = (int)peripheral.state;
    if (peripheral.state == CBManagerStatePoweredOn && !self.advStarted) {
        self.advStarted = YES;
        CBMutableCharacteristic *ch = [[CBMutableCharacteristic alloc]
            initWithType:self.charUUID
              properties:CBCharacteristicPropertyRead | CBCharacteristicPropertyWrite
                   value:nil
             permissions:CBAttributePermissionsReadable | CBAttributePermissionsWriteable];
        CBMutableService *svc = [[CBMutableService alloc] initWithType:self.serviceUUID primary:YES];
        svc.characteristics = @[ch];
        [peripheral addService:svc];
        [peripheral startAdvertising:@{
            CBAdvertisementDataServiceUUIDsKey: @[self.serviceUUID],
            CBAdvertisementDataLocalNameKey: @"qvanise-bt",
        }];
    }
}

- (void)peripheralManagerDidStartAdvertising:(CBPeripheralManager *)peripheral error:(NSError *)error {
    (void)peripheral;
    if (!error) {
        self.advOk = 1;
        self.advErr = 0;
    } else {
        self.advOk = -1;
        self.advErr = (int)error.code;
    }
    [self sendReportAsync];
}

#pragma mark - CBCentralManagerDelegate

- (void)centralManagerDidUpdateState:(CBCentralManager *)central {
    self.stateCallbacks++;
    self.auth = (int)CBManager.authorization;
    self.centralState = (int)central.state;
    if (central.state == CBManagerStatePoweredOn && !self.scanStarted && !self.done) {
        self.scanStarted = YES;
        [central scanForPeripheralsWithServices:nil
                                        options:@{
            CBCentralManagerScanOptionAllowDuplicatesKey: @YES,
            CBCentralManagerScanOptionIsPrivilegedDaemonKey: @YES,
            CBCentralManagerScanOptionActive: @YES,
            CBCentralManagerScanOptionRequiresActive: @YES,
            CBCentralManagerScanOptionUsecase: @(0x20000),
        }];
        __weak typeof(self) weakSelf = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 15 * NSEC_PER_SEC), self.queue, ^{
            BleProbe *s = weakSelf;
            if (!s || s.done || s.connectPhaseStarted) return;
            [s beginConnectCandidates];
        });
    }
    [self sendReportAsync];
}

- (void)centralManager:(CBCentralManager *)central
 didDiscoverPeripheral:(CBPeripheral *)peripheral
     advertisementData:(NSDictionary<NSString *, id> *)advertisementData
                  RSSI:(NSNumber *)RSSI {
    (void)central;
    if (self.done || self.connectPhaseStarted) return;
    NSInteger rssiVal = RSSI ? RSSI.integerValue : -127;
    if (rssiVal == 127) rssiVal = -127;
    id connObj = advertisementData[CBAdvertisementDataIsConnectable];
    BOOL connectable = connObj ? [connObj boolValue] : NO;
    BleCandidate *existing = self.candidates[peripheral.identifier];
    if (!existing) {
        BleCandidate *c = [BleCandidate new];
        c.peripheral = peripheral;
        c.rssi = rssiVal;
        c.connectable = connectable;
        self.candidates[peripheral.identifier] = c;
        self.discoveredCount = (unsigned)self.candidates.count;
        if (connectable) self.connectableCount++;
    } else {
        if (rssiVal > existing.rssi) existing.rssi = rssiVal;
        if (connectable && !existing.connectable) {
            existing.connectable = YES;
            self.connectableCount++;
        }
    }
}

- (void)beginConnectCandidates {
    if (self.done || self.connectPhaseStarted) return;
    self.connectPhaseStarted = YES;
    [self.central stopScan];
    NSMutableArray<BleCandidate *> *list = [NSMutableArray new];
    for (BleCandidate *c in self.candidates.allValues) {
        if (c.connectable && c.rssi > -100) [list addObject:c];
    }
    [list sortUsingComparator:^NSComparisonResult(BleCandidate *a, BleCandidate *b) {
        BOOL aGood = a.rssi > -85;
        BOOL bGood = b.rssi > -85;
        if (aGood != bGood) return aGood ? NSOrderedAscending : NSOrderedDescending;
        if (a.rssi > b.rssi) return NSOrderedAscending;
        if (a.rssi < b.rssi) return NSOrderedDescending;
        return NSOrderedSame;
    }];
    if (list.count > 8) {
        [self.connectOrder addObjectsFromArray:[list subarrayWithRange:NSMakeRange(0, 8)]];
    } else {
        [self.connectOrder addObjectsFromArray:list];
    }
    self.candidateIndex = 0;
    [self tryNextCandidate];
}

- (void)tryNextCandidate {
    if (self.done) return;
    if (self.gattReads >= 1 || self.candidateIndex >= self.connectOrder.count) {
        [self finishProbe];
        return;
    }
    BleCandidate *c = self.connectOrder[self.candidateIndex++];
    self.activePeer = c.peripheral;
    self.activePeer.delegate = self;
    [self.pendingReads removeAllObjects];
    NSUInteger token = ++self.attemptToken;
    [self.central connectPeripheral:self.activePeer options:nil];

    __weak typeof(self) weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 6 * NSEC_PER_SEC), self.queue, ^{
        BleProbe *s = weakSelf;
        if (!s || s.done || s.attemptToken != token) return;
        s.failures++;
        if (s.activePeer) {
            s.activePeer.delegate = nil;
            [s.central cancelPeripheralConnection:s.activePeer];
            s.activePeer = nil;
        }
        [s tryNextCandidate];
    });
}

- (void)centralManager:(CBCentralManager *)central didConnectPeripheral:(CBPeripheral *)peripheral {
    (void)central;
    if (self.done || peripheral != self.activePeer) return;
    self.connectedCount++;
    [peripheral discoverServices:nil];
    [self sendReportAsync];
}

- (void)centralManager:(CBCentralManager *)central
didFailToConnectPeripheral:(CBPeripheral *)peripheral
                 error:(NSError *)error {
    (void)central;
    (void)error;
    if (self.done || peripheral != self.activePeer) return;
    self.failures++;
    self.attemptToken++;
    self.activePeer.delegate = nil;
    self.activePeer = nil;
    [self tryNextCandidate];
}

- (void)centralManager:(CBCentralManager *)central
didDisconnectPeripheral:(CBPeripheral *)peripheral
                 error:(NSError *)error {
    (void)central;
    (void)error;
    if (self.done || peripheral != self.activePeer) return;
    self.attemptToken++;
    self.activePeer.delegate = nil;
    self.activePeer = nil;
    if (self.gattReads >= 1) [self finishProbe];
    else [self tryNextCandidate];
}

#pragma mark - CBPeripheralDelegate

- (void)peripheral:(CBPeripheral *)peripheral didDiscoverServices:(NSError *)error {
    if (self.done || peripheral != self.activePeer) return;
    if (error || !peripheral.services.count) {
        self.failures++;
        self.attemptToken++;
        peripheral.delegate = nil;
        [self.central cancelPeripheralConnection:peripheral];
        self.activePeer = nil;
        [self tryNextCandidate];
        return;
    }
    self.servicesCount += (unsigned)peripheral.services.count;
    NSUInteger limit = peripheral.services.count < 4 ? peripheral.services.count : 4;
    for (NSUInteger i = 0; i < limit; i++) {
        [peripheral discoverCharacteristics:nil forService:peripheral.services[i]];
    }
    [self sendReportAsync];
}

- (void)peripheral:(CBPeripheral *)peripheral
didDiscoverCharacteristicsForService:(CBService *)service
             error:(NSError *)error {
    if (self.done || peripheral != self.activePeer) return;
    if (error) {
        self.failures++;
        return;
    }
    self.charsCount += (unsigned)service.characteristics.count;
    for (CBCharacteristic *ch in service.characteristics) {
        if ((ch.properties & CBCharacteristicPropertyRead) && self.pendingReads.count < 4) {
            [self.pendingReads addObject:ch];
        }
    }
    if (self.pendingReads.count > 0 && self.gattReads == 0) {
        CBCharacteristic *ch = self.pendingReads.firstObject;
        [self.pendingReads removeObjectAtIndex:0];
        [peripheral readValueForCharacteristic:ch];
    }
}

- (void)peripheral:(CBPeripheral *)peripheral
didUpdateValueForCharacteristic:(CBCharacteristic *)characteristic
             error:(NSError *)error {
    if (self.done || peripheral != self.activePeer) return;
    if (!error && characteristic.value.length > 0) {
        self.gattReads++;
        self.gattBytes += (unsigned)characteristic.value.length;
    } else if (error) {
        self.failures++;
    }
    if (self.gattReads >= 1) {
        [self finishProbe];
        return;
    }
    if (self.pendingReads.count > 0) {
        CBCharacteristic *next = self.pendingReads.firstObject;
        [self.pendingReads removeObjectAtIndex:0];
        [peripheral readValueForCharacteristic:next];
    }
}

@end

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    @autoreleasepool {
        g_host = argv[1];
        g_session = argv[2];
        BleProbe *probe = [[BleProbe alloc] initWithSession:@(g_session)];
        if (!probe) return 3;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            double deadline = mono_sec() + 140.0;
            while (send_http_get("hello") != 0) {
                if (mono_sec() > deadline) exit(4);
                sleep(2);
            }
            sleep(15);
            [probe start];
        });
        NSRunLoop *rl = [NSRunLoop mainRunLoop];
        [rl addPort:[NSMachPort port] forMode:NSDefaultRunLoopMode];
        [rl run];
    }
    return 0;
}
