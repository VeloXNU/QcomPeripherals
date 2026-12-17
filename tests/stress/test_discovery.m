// macOS host test. No real CBCentralManager or radio is created.
#import "RadioLoadCore.h"
#include <assert.h>

@interface FakeCentral : NSObject
@property CBManagerState state;
@property(nonatomic,weak) id delegate;
@property unsigned scans, connections, stops;
@end
@implementation FakeCentral
- (void)scanForPeripheralsWithServices:(NSArray *)services options:(NSDictionary *)options {
    assert(self.state==CBManagerStatePoweredOn && services.count==1 && services[0]==serviceID);
    ++_scans;
}
- (void)stopScan { ++_stops; }
- (void)connectPeripheral:(id)p options:(NSDictionary *)options { ++_connections; }
@end

@interface FakePeer : NSObject
@property(nonatomic,weak) id delegate;
@end
@implementation FakePeer
@end

static void scenario(BOOL readyFirst) {
    RadioLoad *radio=[RadioLoad new];
    FakeCentral *central=[FakeCentral new];
    CBCentralManager *m=(id)central;
    CBPeripheral *p=(id)[FakePeer new];
    radio.manager=m;
    dispatch_queue_t queue=dispatch_queue_create("test.discovery",DISPATCH_QUEUE_SERIAL);
    radio.callbackQueue=queue;
    phase=1; drops=0; failures=0;
    dispatch_sync(queue, ^{
        central.state=readyFirst ? CBManagerStatePoweredOn : CBManagerStateUnknown;
        [radio centralManagerDidUpdateState:m];
        assert(!central.scans);
    });
    phase=2;
    [radio beginDiscovery];
    dispatch_sync(queue, ^{
        assert(central.scans==(unsigned)readyFirst);
        central.state=CBManagerStatePoweredOn;
        [radio centralManagerDidUpdateState:m];
        [radio centralManagerDidUpdateState:m];
        assert(central.scans==1);
        [radio centralManager:m didDiscoverPeripheral:p advertisementData:@{} RSSI:@0];
        [radio centralManager:m didDiscoverPeripheral:p advertisementData:@{} RSSI:@0];
        [radio centralManagerDidUpdateState:m];
        assert(central.connections==1 && central.stops==1 && stage==20 && central.scans==1);
        [radio centralManager:m didFailToConnectPeripheral:p error:nil];
        assert(central.scans==2 && failures==1 && !p.delegate);
        [radio centralManager:m didDiscoverPeripheral:p advertisementData:@{} RSSI:@0];
        [radio centralManager:m didDisconnectPeripheral:p error:nil];
        assert(central.scans==3 && drops==1);
        [radio centralManager:m didDiscoverPeripheral:p advertisementData:@{} RSSI:@0];
        central.state=CBManagerStatePoweredOff;
        [radio centralManagerDidUpdateState:m];
        [radio centralManager:m didDisconnectPeripheral:p error:nil];
        assert(drops==2 && !radio.peer && !p.delegate);
        central.state=CBManagerStatePoweredOn;
        [radio centralManagerDidUpdateState:m];
        assert(central.scans==4);
        phase=4;
        [radio centralManager:m didDiscoverPeripheral:p advertisementData:@{} RSSI:@0];
        assert(!radio.peer);
    });
    [radio finish];
    phase=2; stage=1;
    dispatch_sync(queue, ^{
        [radio centralManagerDidUpdateState:m];
        assert(central.scans==4 && stage==1);
    });
}

int main(void) {
    @autoreleasepool {
        serviceID=[CBUUID UUIDWithString:@"1234"];
        scenario(YES);
        scenario(NO);
        puts("Discovery ordering, deduplication, link loss and shutdown passed");
    }
}
