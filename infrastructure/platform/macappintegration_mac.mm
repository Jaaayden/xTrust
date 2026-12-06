#include "infrastructure/platform/macappintegration.h"

#import <Cocoa/Cocoa.h>

namespace MacAppIntegration
{
void setDockIconVisible(bool visible, bool activateApp)
{
    @autoreleasepool
    {
        if (NSApp == nil)
        {
            return;
        }

        const NSApplicationActivationPolicy targetPolicy = visible
            ? NSApplicationActivationPolicyRegular
            : NSApplicationActivationPolicyAccessory;
        if ([NSApp activationPolicy] != targetPolicy)
        {
            [NSApp setActivationPolicy:targetPolicy];
        }

        if (activateApp)
        {
            [NSApp activateIgnoringOtherApps:YES];
        }
    }
}

void activateApplication()
{
    @autoreleasepool
    {
        if (NSApp != nil)
        {
            [NSApp activateIgnoringOtherApps:YES];
        }
    }
}
}
