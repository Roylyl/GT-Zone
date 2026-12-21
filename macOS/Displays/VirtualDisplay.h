#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>

NS_ASSUME_NONNULL_BEGIN

/// The lifetime of this object is the lifetime of one WindowServer display.
@interface GTVirtualDisplay : NSObject
@property (class, nonatomic, readonly) BOOL supported;
@property (nonatomic, readonly) CGDirectDisplayID displayID;
- (nullable instancetype)initWithName:(NSString *)name
                                width:(uint32_t)width
                               height:(uint32_t)height
                                   hz:(uint32_t)hz
                               serial:(uint32_t)serial;
- (instancetype)init NS_UNAVAILABLE;
@end

NS_ASSUME_NONNULL_END
