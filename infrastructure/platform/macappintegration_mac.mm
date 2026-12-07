#include "infrastructure/platform/macappintegration.h"

#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

#include <QCoreApplication>
#include <QMetaObject>

namespace
{
std::function<void()> g_reopenHandler;
bool g_reopenInstalled = false;

BOOL xtrustHandleReopen(id, SEL, NSApplication *, BOOL)
{
    if (qApp != nullptr)
    {
        QMetaObject::invokeMethod(
            qApp,
            []()
            {
                if (g_reopenHandler)
                {
                    g_reopenHandler();
                }
            },
            Qt::QueuedConnection
        );
    }
    return NO;
}
} // namespace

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

void installReopenHandler(std::function<void()> onReopen)
{
    g_reopenHandler = std::move(onReopen);

    @autoreleasepool
    {
        if (g_reopenInstalled || NSApp == nil)
        {
            return;
        }

        id delegate = [NSApp delegate];
        if (delegate == nil)
        {
            return;
        }

        Class delegateClass = [delegate class];
        SEL reopenSelector = @selector(applicationShouldHandleReopen:hasVisibleWindows:);
        Method existingMethod = class_getInstanceMethod(delegateClass, reopenSelector);
        if (existingMethod != nullptr)
        {
            method_setImplementation(existingMethod, reinterpret_cast<IMP>(xtrustHandleReopen));
        }
        else
        {
            class_addMethod(
                delegateClass,
                reopenSelector,
                reinterpret_cast<IMP>(xtrustHandleReopen),
                "B@:@B"
            );
        }
        g_reopenInstalled = true;
    }
}
}
