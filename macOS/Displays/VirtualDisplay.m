#import "VirtualDisplay.h"

// CGVirtualDisplay is private SPI. Resolve it at run time so that a missing
// implementation cannot prevent the console from launching.
@interface CGVirtualDisplayDescriptor : NSObject
@property (nonatomic, copy) NSString *name;
@property (nonatomic) uint32_t vendorID, productID, serialNum, maxPixelsWide, maxPixelsHigh;
@property (nonatomic) CGSize sizeInMillimeters;
@property (nonatomic) CGPoint redPrimary, greenPrimary, bluePrimary, whitePoint;
@property (nonatomic, strong) dispatch_queue_t queue;
@end

@interface CGVirtualDisplayMode : NSObject
- (instancetype)initWithWidth:(uint32_t)width height:(uint32_t)height refreshRate:(double)rate;
@end

@interface CGVirtualDisplaySettings : NSObject
@property (nonatomic) uint32_t hiDPI;
@property (nonatomic, copy) NSArray<CGVirtualDisplayMode *> *modes;
@end

@interface CGVirtualDisplay : NSObject
@property (nonatomic, readonly) CGDirectDisplayID displayID;
- (instancetype)initWithDescriptor:(CGVirtualDisplayDescriptor *)descriptor;
- (BOOL)applySettings:(CGVirtualDisplaySettings *)settings;
@end

@implementation GTVirtualDisplay {
    CGVirtualDisplay *_display;
}

+ (BOOL)supported {
    Class display = NSClassFromString(@"CGVirtualDisplay");
    return [display instancesRespondToSelector:@selector(initWithDescriptor:)] &&
           [display instancesRespondToSelector:@selector(applySettings:)] &&
           [display instancesRespondToSelector:@selector(displayID)] &&
           [NSClassFromString(@"CGVirtualDisplayMode") instancesRespondToSelector:@selector(initWithWidth:height:refreshRate:)] &&
           [NSClassFromString(@"CGVirtualDisplaySettings") instancesRespondToSelector:@selector(setModes:)] &&
           [NSClassFromString(@"CGVirtualDisplayDescriptor") instancesRespondToSelector:@selector(setSerialNum:)];
}

- (instancetype)initWithName:(NSString *)name width:(uint32_t)width height:(uint32_t)height
                          hz:(uint32_t)hz serial:(uint32_t)serial {
    if (!(self = [super init]) || !GTVirtualDisplay.supported) return nil;
    @try {
        CGVirtualDisplayDescriptor *descriptor = [NSClassFromString(@"CGVirtualDisplayDescriptor") new];
        descriptor.queue = dispatch_get_main_queue();
        descriptor.name = name;
        descriptor.vendorID = 0x1e9a;  // GTZ
        descriptor.productID = 1;
        descriptor.serialNum = serial;
        descriptor.maxPixelsWide = width;
        descriptor.maxPixelsHigh = height;
        descriptor.sizeInMillimeters = CGSizeMake(width * 25.4 / 110, height * 25.4 / 110);
        descriptor.redPrimary = CGPointMake(0.64, 0.33);
        descriptor.greenPrimary = CGPointMake(0.30, 0.60);
        descriptor.bluePrimary = CGPointMake(0.15, 0.06);
        descriptor.whitePoint = CGPointMake(0.3127, 0.3290);

        CGVirtualDisplayMode *mode = [(CGVirtualDisplayMode *)[NSClassFromString(@"CGVirtualDisplayMode") alloc]
            initWithWidth:width height:height refreshRate:hz];
        if (!mode) return nil;
        CGVirtualDisplaySettings *settings = [NSClassFromString(@"CGVirtualDisplaySettings") new];
        settings.hiDPI = 0;  // one desktop point per pixel, including 4K sources
        settings.modes = @[mode];
        _display = [(CGVirtualDisplay *)[NSClassFromString(@"CGVirtualDisplay") alloc] initWithDescriptor:descriptor];
        if (!settings || ![_display applySettings:settings] || !_display.displayID) return nil;
        _displayID = _display.displayID;
        return self;
    } @catch (NSException *exception) {
        NSLog(@"GT-Zone: %@ failed to create %@ (%@)", exception.name, name, exception.reason);
        return nil;
    }
}
@end
