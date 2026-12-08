#include "infrastructure/platform/macappintegration.h"

#import <Cocoa/Cocoa.h>
#import <UserNotifications/UserNotifications.h>
#import <objc/runtime.h>

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QMenu>
#include <QMetaObject>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QUuid>
#include <QWidget>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_map>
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

struct UnifiedTitleBarState
{
    QPointer<QWidget> widget;
    std::function<bool(const QPoint &)> isDraggableHeaderPoint;
    id mouseDownMonitor = nil;
};

std::unordered_map<QWidget *, std::shared_ptr<UnifiedTitleBarState>> g_unifiedTitleBars;

bool isOffscreenPlatform()
{
    return QGuiApplication::platformName().compare(
        QStringLiteral("offscreen"),
        Qt::CaseInsensitive
    ) == 0;
}

bool isPointInNativeWindowControls(NSWindow *nsWindow, NSPoint windowPoint)
{
    if (nsWindow == nil)
    {
        return false;
    }

    NSView *themeFrame = nsWindow.contentView != nil ? [nsWindow.contentView superview] : nil;
    if (themeFrame != nil)
    {
        NSView *hitView = [themeFrame hitTest:windowPoint];
        if (hitView != nil && [hitView isKindOfClass:[NSControl class]])
        {
            return true;
        }
    }

    const NSWindowButton buttons[] = {
        NSWindowCloseButton,
        NSWindowMiniaturizeButton,
        NSWindowZoomButton
    };
    bool hasTrafficLightsUnion = false;
    NSRect trafficLightsUnion = NSZeroRect;
    for (NSWindowButton buttonType : buttons)
    {
        NSButton *btn = [nsWindow standardWindowButton:buttonType];
        if (btn != nil && !btn.hidden)
        {
            const NSRect buttonRect = [btn convertRect:btn.bounds toView:nil];
            trafficLightsUnion = hasTrafficLightsUnion
                ? NSUnionRect(trafficLightsUnion, buttonRect)
                : buttonRect;
            hasTrafficLightsUnion = true;
        }
    }

    if (hasTrafficLightsUnion && NSPointInRect(windowPoint, trafficLightsUnion))
    {
        return true;
    }

    return false;
}

bool shouldHandleUnifiedTitleBarPoint(
    NSWindow *targetNsWindow,
    NSView *contentView,
    QWidget *targetWidget,
    NSPoint windowPoint,
    const std::function<bool(const QPoint &)> &isDraggableHeaderPoint
)
{
    if (targetNsWindow == nil
        || contentView == nil
        || targetWidget == nullptr
        || !isDraggableHeaderPoint)
    {
        return false;
    }

    if (isPointInNativeWindowControls(targetNsWindow, windowPoint))
    {
        return false;
    }

    const NSRect windowFrame = targetNsWindow.frame;
    const CGFloat windowWidth = NSWidth(windowFrame);
    const CGFloat windowHeight = NSHeight(windowFrame);
    const CGFloat fromTop = windowHeight - windowPoint.y;
    if (windowPoint.x < 3.0
        || windowPoint.x > windowWidth - 3.0
        || fromTop < 3.0
        || windowPoint.y < 3.0)
    {
        return false;
    }

    const NSPoint localPt = [contentView convertPoint:windowPoint fromView:nil];
    const CGFloat qtRawY = [contentView isFlipped]
        ? localPt.y
        : (NSHeight(contentView.bounds) - localPt.y);
    const int qtX = static_cast<int>(std::lround(localPt.x));
    const int qtY = static_cast<int>(std::lround(qtRawY));

    if (qtX >= 0
        && qtX < targetWidget->width()
        && qtY >= 0
        && qtY < targetWidget->height())
    {
        return isDraggableHeaderPoint(QPoint(qtX, qtY));
    }

    const CGFloat titlebarHeight = std::max<CGFloat>(
        0.0,
        windowHeight - NSMaxY(targetNsWindow.contentLayoutRect)
    );
    return fromTop < titlebarHeight;
}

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

void configureUnifiedTitleBar(
    QWidget *window,
    std::function<bool(const QPoint &)> isDraggableHeaderPoint
)
{
    @autoreleasepool
    {
        if (window == nullptr || isOffscreenPlatform())
        {
            return;
        }

        // Always register the hit-test callback and monitor even before show(),
        // because [view window] is nil in Qt 6 until the widget becomes visible.
        auto &state = g_unifiedTitleBars[window];
        if (!state)
        {
            state = std::make_shared<UnifiedTitleBarState>();
            state->widget = window;
        }
        if (isDraggableHeaderPoint)
        {
            state->isDraggableHeaderPoint = std::move(isDraggableHeaderPoint);
        }

        if (state->mouseDownMonitor == nil)
        {
            std::weak_ptr<UnifiedTitleBarState> weakState = state;
            state->mouseDownMonitor = [NSEvent
                addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown
                                             handler:^NSEvent *(NSEvent *event) {
                @autoreleasepool
                {
                    if (event == nil || event.type != NSEventTypeLeftMouseDown)
                    {
                        return event;
                    }

                    auto locked = weakState.lock();
                    if (!locked)
                    {
                        return event;
                    }

                    QWidget *targetWidget = locked->widget.data();
                    if (targetWidget == nullptr
                        || !targetWidget->isVisible()
                        || !locked->isDraggableHeaderPoint)
                    {
                        return event;
                    }

                    if (QApplication::activeModalWidget() != nullptr
                        || QApplication::activePopupWidget() != nullptr)
                    {
                        return event;
                    }

                    WId wid = targetWidget->internalWinId();
                    if (wid == 0 && targetWidget->windowHandle() != nullptr)
                    {
                        wid = targetWidget->windowHandle()->winId();
                    }
                    if (wid == 0)
                    {
                        return event;
                    }

                    NSView *contentView = (__bridge NSView *)reinterpret_cast<void *>(wid);
                    if (contentView == nil)
                    {
                        return event;
                    }

                    NSWindow *targetNsWindow = [contentView window];
                    if (targetNsWindow == nil
                        || event.window != targetNsWindow
                        || targetNsWindow.attachedSheet != nil
                        || (targetNsWindow.styleMask & NSWindowStyleMaskFullScreen) != 0)
                    {
                        return event;
                    }

                    const NSPoint windowPoint = event.locationInWindow;
                    if (!shouldHandleUnifiedTitleBarPoint(
                            targetNsWindow,
                            contentView,
                            targetWidget,
                            windowPoint,
                            locked->isDraggableHeaderPoint))
                    {
                        return event;
                    }

                    if (event.clickCount == 2)
                    {
                        NSString *action = [[NSUserDefaults standardUserDefaults]
                            stringForKey:@"AppleActionOnDoubleClick"];
                        if ([action isEqualToString:@"None"])
                        {
                            return nil;
                        }
                        if ([action isEqualToString:@"Minimize"])
                        {
                            [targetNsWindow performMiniaturize:nil];
                            return nil;
                        }
                        [targetNsWindow performZoom:nil];
                        return nil;
                    }

                    if (event.clickCount == 1)
                    {
                        if ((event.modifierFlags & NSEventModifierFlagCommand) == 0)
                        {
                            if (![NSApp isActive])
                            {
                                [NSApp activateIgnoringOtherApps:YES];
                            }
                            [targetNsWindow makeKeyAndOrderFront:nil];
                        }
                        [targetNsWindow performWindowDragWithEvent:event];
                        return nil;
                    }

                    return event;
                }
            }];
        }

        WId wid = window->internalWinId();
        if (wid == 0 && window->windowHandle() != nullptr)
        {
            wid = window->windowHandle()->winId();
        }
        if (wid == 0)
        {
            return;
        }

        NSView *view = (__bridge NSView *)reinterpret_cast<void *>(wid);
        NSWindow *nsWindow = view != nil ? [view window] : nil;
        if (nsWindow == nil)
        {
            return;
        }

        if ((nsWindow.styleMask & NSWindowStyleMaskFullSizeContentView) == 0)
        {
            nsWindow.styleMask |= NSWindowStyleMaskFullSizeContentView;
        }
        nsWindow.titlebarAppearsTransparent = YES;
        nsWindow.titleVisibility = NSWindowTitleHidden;
        nsWindow.movable = YES;
        if (@available(macOS 11.0, *))
        {
            nsWindow.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
        }
    }
}

void removeUnifiedTitleBar(QWidget *window)
{
    @autoreleasepool
    {
        if (window == nullptr)
        {
            return;
        }
        const auto it = g_unifiedTitleBars.find(window);
        if (it == g_unifiedTitleBars.end())
        {
            return;
        }
        if (it->second && it->second->mouseDownMonitor != nil)
        {
            [NSEvent removeMonitor:it->second->mouseDownMonitor];
            it->second->mouseDownMonitor = nil;
        }
        g_unifiedTitleBars.erase(it);
    }
}

bool isUnifiedTitleBarPointDraggable(QWidget *window, const QPoint &pointFromTopLeft)
{
    @autoreleasepool
    {
        if (window == nullptr || isOffscreenPlatform())
        {
            return false;
        }

        const auto it = g_unifiedTitleBars.find(window);
        if (it == g_unifiedTitleBars.end() || !it->second)
        {
            return false;
        }

        const auto &state = it->second;
        if (!window->isVisible() || !state->isDraggableHeaderPoint)
        {
            return false;
        }

        WId wid = window->internalWinId();
        if (wid == 0 && window->windowHandle() != nullptr)
        {
            wid = window->windowHandle()->winId();
        }
        if (wid == 0)
        {
            return false;
        }

        NSView *contentView = (__bridge NSView *)reinterpret_cast<void *>(wid);
        if (contentView == nil)
        {
            return false;
        }

        NSWindow *targetNsWindow = [contentView window];
        if (targetNsWindow == nil
            || targetNsWindow.attachedSheet != nil
            || (targetNsWindow.styleMask & NSWindowStyleMaskFullScreen) != 0)
        {
            return false;
        }

        const NSPoint windowPoint = NSMakePoint(
            pointFromTopLeft.x(),
            NSHeight(targetNsWindow.frame) - pointFromTopLeft.y()
        );
        return shouldHandleUnifiedTitleBarPoint(
            targetNsWindow,
            contentView,
            window,
            windowPoint,
            state->isDraggableHeaderPoint
        );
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
