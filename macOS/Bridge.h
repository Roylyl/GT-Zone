#import <Foundation/Foundation.h>
#import "Displays/VirtualDisplay.h"
#import "Tracking/GTTracking.h"

int GTCurrentLanguage(void);
void GTSetLanguage(int language);
NSString *_Nonnull GTTranslate(NSString *_Nonnull text);
