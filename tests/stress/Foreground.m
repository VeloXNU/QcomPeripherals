// Compile only this translation unit in an iOS UIKit application target.
#import <UIKit/UIKit.h>
#import "RadioLoadCore.h"

static BOOL snapshot(unsigned ms) {
    ble=0;
    int wifi=report(ms);
    ble=1;
    return report(ms)==0 && wifi==0;
}

@interface LoadApp : UIResponder <UIApplicationDelegate>
@property(nonatomic,strong) UIWindow *window;
@property(nonatomic,strong) UILabel *label;
@property(nonatomic,strong) RadioLoad *radio;
@property(nonatomic,strong) UITextField *address;
@property(nonatomic,strong) UITextField *identifier;
@property(nonatomic,strong) UIStackView *form;
@property(nonatomic) BOOL bluetoothOnly;
@end

@implementation LoadApp
- (void)show:(NSString *)message {
    dispatch_async(dispatch_get_main_queue(), ^{ self.label.text=message; });
}
- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)options {
    self.window=[[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    UIViewController *vc=[UIViewController new];
    NSDictionary *info=NSBundle.mainBundle.infoDictionary;
    self.label=[UILabel new];
    self.label.numberOfLines=0;
    self.label.textAlignment=NSTextAlignmentCenter;
    self.label.text=@"RadioLoad · 蓝牙单测只需输入 8 位会话编号";
    self.address=[UITextField new];
    self.address.placeholder=@"Windows IPv4（仅联合测试需要）";
    self.address.keyboardType=UIKeyboardTypeNumbersAndPunctuation;
    self.address.text=info[@"QWHost"];
    self.identifier=[UITextField new];
    self.identifier.placeholder=@"会话编号或 UUID";
    self.identifier.text=info[@"QWSession"];
    for (UITextField *field in @[self.address,self.identifier]) {
        field.borderStyle=UITextBorderStyleRoundedRect;
        field.autocorrectionType=UITextAutocorrectionTypeNo;
        field.autocapitalizationType=UITextAutocapitalizationTypeNone;
        field.clearButtonMode=UITextFieldViewModeWhileEditing;
    }
    UIButton *single=[UIButton buttonWithType:UIButtonTypeSystem];
    UIButton *both=[UIButton buttonWithType:UIButtonTypeSystem];
    both.tag=1;
    [single setTitle:@"蓝牙读写 · 90 秒" forState:UIControlStateNormal];
    [both setTitle:@"Wi-Fi 与蓝牙联合测试" forState:UIControlStateNormal];
    for (UIButton *button in @[single,both])
        [button addTarget:self action:@selector(begin:) forControlEvents:UIControlEventTouchUpInside];
    self.form=[[UIStackView alloc] initWithArrangedSubviews:@[self.identifier,self.address,single,both]];
    self.form.axis=UILayoutConstraintAxisVertical;
    self.form.spacing=12;
    UIStackView *stack=[[UIStackView alloc] initWithArrangedSubviews:@[self.label,self.form]];
    stack.axis=UILayoutConstraintAxisVertical;
    stack.spacing=20;
    stack.translatesAutoresizingMaskIntoConstraints=NO;
    vc.view.backgroundColor=UIColor.systemBackgroundColor;
    [vc.view addSubview:stack];
    UILayoutGuide *safe=vc.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [stack.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:24],
        [stack.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-24],
        [stack.topAnchor constraintEqualToAnchor:safe.topAnchor constant:32]]];
    self.window.rootViewController=vc;
    [self.window makeKeyAndVisible];
    return YES;
}
- (void)begin:(UIButton *)button {
    if (self.radio) return;
    [self.window endEditing:YES];
    self.bluetoothOnly=button.tag==0;
    NSString *ip=self.address.text;
    NSString *code=self.identifier.text;
    if (self.bluetoothOnly && code.length==8 &&
        [code rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"0123456789"].invertedSet].location==NSNotFound)
        code=[@"3c24c7cd-3837-48f6-b301-10aa" stringByAppendingString:code];
    NSUUID *uuid=[[NSUUID alloc] initWithUUIDString:code ?: @""];
    struct in_addr address;
    if (!uuid || (!self.bluetoothOnly && (!ip.length || inet_pton(AF_INET,ip.UTF8String,&address)!=1))) {
        [self show:self.bluetoothOnly ? @"请输入 8 位数字或 UUID" : @"请输入完整 UUID 和 Windows IPv4"];
        return;
    }
    self.form.hidden=YES;
    verified=errors=serial=0;
    stage=0; phase=0; reads=0; cycles=0; failures=0; drops=0;
    if (!self.bluetoothOnly) host=strdup(ip.UTF8String);
    session=strdup(uuid.UUIDString.lowercaseString.UTF8String);
    uuid_t bytes;
    [uuid getUUIDBytes:bytes];
    serviceID=[CBUUID UUIDWithNSUUID:uuid];
    bytes[15]^=1;
    valueID=[CBUUID UUIDWithNSUUID:[[NSUUID alloc] initWithUUIDBytes:bytes]];
    for (unsigned i=0;i<sizeof reference;i++) reference[i]=(unsigned char)i;
    self.radio=[RadioLoad new];
    UIApplication.sharedApplication.idleTimerDisabled=YES;
    [self show:@"Waiting for Bluetooth access"];
    [self.radio start];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0), ^{
        [self measure];
        if (phase!=4) [self.radio finish];
        dispatch_async(dispatch_get_main_queue(), ^{
            free(host); host=NULL;
            free(session); session=NULL;
            self.radio=nil;
            self.form.hidden=NO;
            self.identifier.text=@"";
            UIApplication.sharedApplication.idleTimerDisabled=NO;
        });
    });
}
- (void)measure {
    double deadline=now()+90;
    while (stage!=15 && stage!=135) {
        unsigned current=atomic_load(&stage);
        if (now()>deadline || current==13 || current==12 || current==3 ||
            (current>=110 && current<130)) {
            [self show:[NSString stringWithFormat:@"Check Bluetooth access\nStage %u",atomic_load(&stage)]];
            return;
        }
        sleep(2);
    }
    if (self.bluetoothOnly) {
        phase=2;
        [self.radio beginDiscovery];
        double start=now();
        while (now()-start < 90) {
            [self show:[NSString stringWithFormat:@"蓝牙单测 %.0f / 90 秒\n阶段 %u · 读取 %u · 写入确认 %u\n错误 %u · 断开 %u",
                 now()-start,atomic_load(&stage),atomic_load(&reads),atomic_load(&cycles),
                 atomic_load(&failures),atomic_load(&drops)]];
            sleep(1);
        }
        [self.radio finish];
        [self show:[NSString stringWithFormat:@"测试结束 · 请核对 Windows 计数\n读取 %u · 写入确认 %u\n错误 %u · 断开 %u",
            atomic_load(&reads),atomic_load(&cycles),atomic_load(&failures),atomic_load(&drops)]];
        return;
    }
    [self show:@"Waiting for the Windows host and local network access"];
    deadline=now()+90;
    while (!snapshot(0)) {
        if (now()>deadline) { [self show:@"No response from Windows"]; return; }
        sleep(2);
    }
    runPhases(YES, ^{
        [self.radio beginDiscovery];
    }, ^(unsigned ms){
        snapshot(ms);
        [self show:[NSString stringWithFormat:@"Phase %u / 3\n%u MiB verified\n%u writes acknowledged",
                    atomic_load(&phase),verified*8,atomic_load(&cycles)]];
    });
    [self.radio finish];
    snapshot(0);
    [self show:@"Finished · Check the Windows report"];
}
@end

int main(int argc, char **argv) {
    @autoreleasepool { return UIApplicationMain(argc,argv,nil,NSStringFromClass(LoadApp.class)); }
}
