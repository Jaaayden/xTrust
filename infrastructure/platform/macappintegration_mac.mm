#include "infrastructure/platform/macappintegration.h"

#import <Cocoa/Cocoa.h>
#import <UserNotifications/UserNotifications.h>
#import <objc/runtime.h>

#include <QCoreApplication>
#include <QMenu>
#include <QMetaObject>
#include <QPointer>
#include <QString>
#include <QUuid>
#include <QWidget>

#include <utility>

namespace
{
std::function<void()> g_reopenHandler;
bool g_reopenInstalled = false;
bool g_notificationAuthRequested = false;
bool g_hasDesiredDockPolicy = false;
bool g_desiredDockIconVisible = false;
bool g_desiredActivateOnPolicy = false;
bool g_launchObserverInstalled = false;

void applyDesiredDockPolicy(bool allowActivateIfVisible)
{
    @autoreleasepool
    {
        if (!g_hasDesiredDockPolicy || NSApp == nil)
        {
            return;
        }

        const NSApplicationActivationPolicy targetPolicy = g_desiredDockIconVisible
            ? NSApplicationActivationPolicyRegular
            : NSApplicationActivationPolicyAccessory;
        if ([NSApp activationPolicy] != targetPolicy)
        {
            [NSApp setActivationPolicy:targetPolicy];
        }

        bool hasVisibleNormalWindow = false;
        if (allowActivateIfVisible)
        {
            for (NSWindow *win in [NSApp windows])
            {
                if (win.isVisible && win.level == NSNormalWindowLevel)
                {
                    hasVisibleNormalWindow = true;
                    break;
                }
            }
        }

        if (g_desiredActivateOnPolicy || hasVisibleNormalWindow)
        {
            [NSApp activateIgnoringOtherApps:YES];
            g_desiredActivateOnPolicy = false;
        }
    }
}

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

NSImage *createMacStatusBarImage()
{
    NSImage *image = [NSImage imageWithSize:NSMakeSize(18.0, 18.0)
                                    flipped:YES
                             drawingHandler:^BOOL(NSRect dstRect) {
        const CGFloat s = MIN(NSWidth(dstRect), NSHeight(dstRect));
        [[NSColor blackColor] setStroke];

        auto strokeRibbon = [&](CGFloat x1, CGFloat y1, CGFloat x2, CGFloat y2, CGFloat width)
        {
            NSBezierPath *path = [NSBezierPath bezierPath];
            [path setLineWidth:width * s];
            [path setLineCapStyle:NSLineCapStyleRound];
            [path setLineJoinStyle:NSLineJoinStyleRound];
            [path moveToPoint:NSMakePoint(x1 * s, y1 * s)];
            [path lineToPoint:NSMakePoint(x2 * s, y2 * s)];
            [path stroke];
        };

        // Three parallel diagonal rounded ribbons mirroring the xTrust app icon
        strokeRibbon(0.20, 0.45, 0.50, 0.16, 0.14);
        strokeRibbon(0.24, 0.72, 0.76, 0.22, 0.15);
        strokeRibbon(0.50, 0.84, 0.80, 0.55, 0.14);
        return YES;
    }];
    [image setTemplate:YES];
    return image;
}
} // namespace

@interface XTrustStatusBarController : NSObject
@property (nonatomic, strong) NSStatusItem *statusItem;
@property (nonatomic, assign) BOOL visible;
@property (nonatomic, assign) BOOL menuOpen;
@property (nonatomic, copy) NSString *tooltipText;
- (void)configureWithMenu:(QMenu *)menu
           beforeShowMenu:(std::function<void()>)beforeShow
               rightClick:(std::function<void()>)rightClick;
- (void)applyVisible:(BOOL)visible;
- (void)applyTooltip:(NSString *)tooltip;
- (void)teardown;
@end

@implementation XTrustStatusBarController
{
    QPointer<QMenu> _qtMenu;
    std::function<void()> _onBeforeShowMenu;
    std::function<void()> _onRightClick;
}

- (void)ensureStatusItemCreated
{
    if (self.statusItem != nil)
    {
        return;
    }

    NSStatusItem *item = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
    NSStatusBarButton *button = item.button;
    if (button != nil)
    {
        button.image = createMacStatusBarImage();
        button.imagePosition = NSImageOnly;
        button.target = self;
        button.action = @selector(handleClick:);
        [button sendActionOn:(NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown)];
        if (self.tooltipText != nil)
        {
            button.toolTip = self.tooltipText;
        }
    }
    item.menu = nil;
    item.visible = self.visible;
    self.statusItem = item;
}

- (void)configureWithMenu:(QMenu *)menu
           beforeShowMenu:(std::function<void()>)beforeShow
               rightClick:(std::function<void()>)rightClick
{
    _qtMenu = menu;
    _onBeforeShowMenu = std::move(beforeShow);
    _onRightClick = std::move(rightClick);
    if (_qtMenu != nullptr)
    {
        (void)_qtMenu->toNSMenu();
    }
    [self ensureStatusItemCreated];
}

- (void)applyVisible:(BOOL)visible
{
    self.visible = visible;
    if (visible)
    {
        [self ensureStatusItemCreated];
    }
    if (self.statusItem != nil)
    {
        self.statusItem.visible = visible;
    }
}

- (void)applyTooltip:(NSString *)tooltip
{
    self.tooltipText = tooltip;
    if (self.statusItem != nil && self.statusItem.button != nil)
    {
        self.statusItem.button.toolTip = tooltip;
    }
}

- (void)handleClick:(id)sender
{
    (void)sender;
    NSEvent *event = [NSApp currentEvent];
    const bool isRightClick = event != nil
        && (event.type == NSEventTypeRightMouseDown
            || event.type == NSEventTypeRightMouseUp
            || (event.modifierFlags & NSEventModifierFlagControl) != 0);

    if (isRightClick)
    {
        if (self.statusItem != nil)
        {
            self.statusItem.menu = nil;
        }
        auto callback = _onRightClick;
        if (callback && qApp != nullptr)
        {
            QMetaObject::invokeMethod(
                qApp,
                [callback]() { callback(); },
                Qt::QueuedConnection
            );
        }
        else if (callback)
        {
            callback();
        }
        return;
    }

    if (self.menuOpen || _qtMenu.isNull() || self.statusItem == nil || self.statusItem.button == nil)
    {
        return;
    }

    self.menuOpen = YES;
    if (_onBeforeShowMenu)
    {
        _onBeforeShowMenu();
    }

    NSMenu *nsMenu = _qtMenu != nullptr ? _qtMenu->toNSMenu() : nil;
    if (nsMenu != nil)
    {
        self.statusItem.menu = nsMenu;
        [self.statusItem.button performClick:nil];
        self.statusItem.menu = nil;
    }
    self.menuOpen = NO;
}

- (void)teardown
{
    _qtMenu.clear();
    _onBeforeShowMenu = nullptr;
    _onRightClick = nullptr;
    if (self.statusItem != nil)
    {
        self.statusItem.menu = nil;
        [[NSStatusBar systemStatusBar] removeStatusItem:self.statusItem];
        self.statusItem = nil;
    }
}

@end

namespace
{
XTrustStatusBarController *g_statusBarController = nil;
} // namespace

namespace MacAppIntegration
{
void setDockIconVisible(bool visible, bool activateApp)
{
    @autoreleasepool
    {
        g_hasDesiredDockPolicy = true;
        g_desiredDockIconVisible = visible;
        g_desiredActivateOnPolicy = activateApp;

        if (NSApp == nil)
        {
            return;
        }

        if (!g_launchObserverInstalled)
        {
            g_launchObserverInstalled = true;
            [[NSNotificationCenter defaultCenter]
                addObserverForName:NSApplicationDidFinishLaunchingNotification
                            object:NSApp
                             queue:nil
                        usingBlock:^(NSNotification *) {
                            dispatch_async(dispatch_get_main_queue(), ^{
                                applyDesiredDockPolicy(true);
                            });
                        }];
        }

        applyDesiredDockPolicy(false);
        dispatch_async(dispatch_get_main_queue(), ^{
            applyDesiredDockPolicy(false);
        });
    }
}

void configureUnifiedTitleBar(QWidget *window)
{
    @autoreleasepool
    {
        if (window == nullptr)
        {
            return;
        }

        NSView *view = (__bridge NSView *)reinterpret_cast<void *>(window->winId());
        if (view == nil)
        {
            return;
        }

        NSWindow *nsWindow = [view window];
        if (nsWindow == nil)
        {
            return;
        }

        nsWindow.styleMask |= NSWindowStyleMaskFullSizeContentView;
        nsWindow.titlebarAppearsTransparent = YES;
        nsWindow.titleVisibility = NSWindowTitleHidden;
        if (@available(macOS 11.0, *))
        {
            nsWindow.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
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

void setupStatusBarItem(
    QMenu *menu,
    std::function<void()> onBeforeShowMenu,
    std::function<void()> onRightClick
)
{
    @autoreleasepool
    {
        if (menu == nullptr)
        {
            return;
        }
        if (g_statusBarController == nil)
        {
            g_statusBarController = [[XTrustStatusBarController alloc] init];
            g_statusBarController.visible = YES;
        }
        [g_statusBarController configureWithMenu:menu
                                  beforeShowMenu:std::move(onBeforeShowMenu)
                                      rightClick:std::move(onRightClick)];
    }
}

void setStatusBarItemVisible(bool visible)
{
    @autoreleasepool
    {
        if (g_statusBarController == nil)
        {
            return;
        }
        [g_statusBarController applyVisible:(visible ? YES : NO)];
    }
}

bool isStatusBarItemVisible()
{
    @autoreleasepool
    {
        return g_statusBarController != nil
            && g_statusBarController.statusItem != nil
            && g_statusBarController.statusItem.visible;
    }
}

void setStatusBarItemTooltip(const QString &tooltip)
{
    @autoreleasepool
    {
        if (g_statusBarController == nil)
        {
            return;
        }
        [g_statusBarController applyTooltip:tooltip.toNSString()];
    }
}

void destroyStatusBarItem()
{
    @autoreleasepool
    {
        if (g_statusBarController != nil)
        {
            [g_statusBarController teardown];
            g_statusBarController = nil;
        }
    }
}

void showNotification(const QString &title, const QString &body)
{
    @autoreleasepool
    {
        if (NSBundle.mainBundle.bundleIdentifier == nil)
        {
            return;
        }

        @try
        {
            UNUserNotificationCenter *center = [UNUserNotificationCenter currentNotificationCenter];
            if (!g_notificationAuthRequested)
            {
                g_notificationAuthRequested = true;
                [center requestAuthorizationWithOptions:(UNAuthorizationOptionAlert | UNAuthorizationOptionSound)
                                      completionHandler:^(BOOL, NSError *) {}];
            }

            UNMutableNotificationContent *content = [[UNMutableNotificationContent alloc] init];
            content.title = title.toNSString();
            content.body = body.toNSString();

            NSString *identifier = QUuid::createUuid().toString(QUuid::WithoutBraces).toNSString();
            UNNotificationRequest *request = [UNNotificationRequest requestWithIdentifier:identifier
                                                                                  content:content
                                                                                  trigger:nil];
            [center addNotificationRequest:request withCompletionHandler:nil];
        }
        @catch (NSException *)
        {
        }
    }
}
}
