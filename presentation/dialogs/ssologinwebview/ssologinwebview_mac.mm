#include "ssologinwebview.h"
#include "ui_ssologinwebview.h"

#import <Cocoa/Cocoa.h>
#import <CoreFoundation/CoreFoundation.h>
#import <WebKit/WebKit.h>

#include <QApplication>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QLayout>
#include <QLineEdit>
#include <QThread>
#include <QTimer>
#include <QWidget>
#include <QWindow>

#include <cstring>
#include <memory>

namespace
{
struct TestLoadState
{
    bool finished = false;
    bool ok = false;
};

struct JsEvalState
{
    bool finished = false;
    QVariant value;
};

bool isOffscreenPlatform()
{
    return QGuiApplication::platformName().compare(QStringLiteral("offscreen"), Qt::CaseInsensitive) == 0;
}

void pumpMacRunLoopForOffscreen()
{
    for (int i = 0; i < 32; ++i)
    {
        if (CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.0, true) != kCFRunLoopRunHandledSource)
        {
            break;
        }
    }
}

NSUUID *deterministicStoreUuid(const QString &profileId)
{
    const QByteArray digest = QCryptographicHash::hash(
        (QStringLiteral("xtrust_") + SsoLoginWebView::safeStorageKey(profileId)).toUtf8(),
        QCryptographicHash::Sha256
    );
    uuid_t bytes;
    std::memcpy(bytes, digest.constData(), sizeof(bytes));
    bytes[6] = static_cast<unsigned char>((bytes[6] & 0x0F) | 0x50);
    bytes[8] = static_cast<unsigned char>((bytes[8] & 0x3F) | 0x80);
    return [[NSUUID alloc] initWithUUIDBytes:bytes];
}

QVariant nsObjectToQVariant(id obj)
{
    if (obj == nil || obj == [NSNull null])
    {
        return {};
    }
    if ([obj isKindOfClass:[NSNumber class]])
    {
        NSNumber *num = (NSNumber *)obj;
        if (CFGetTypeID((__bridge CFTypeRef)num) == CFBooleanGetTypeID())
        {
            return QVariant(num.boolValue);
        }
        const char *type = num.objCType;
        if (type != nullptr && (type[0] == 'd' || type[0] == 'f'))
        {
            return QVariant(num.doubleValue);
        }
        return QVariant::fromValue(num.longLongValue);
    }
    if ([obj isKindOfClass:[NSString class]])
    {
        return QVariant(QString::fromNSString((NSString *)obj));
    }
    return {};
}
} // namespace

@class SsoMacScriptMessageHandler;
@class SsoMacNavigationDelegate;

struct MacWebViewPrivate
{
    WKWebView *webView = nil;
    WKWebsiteDataStore *dataStore = nil;
    WKUserContentController *userContentController = nil;
    SsoMacScriptMessageHandler *messageHandler = nil;
    SsoMacNavigationDelegate *navigationDelegate = nil;
    QWidget *containerWidget = nullptr;
    QTimer *offscreenRunLoopPump = nullptr;
    bool pendingExplicitLoad = false;
    bool inServerRedirect = false;
    std::shared_ptr<TestLoadState> testLoadState;

    static void notifyCredentials(SsoLoginWebView *owner, const QString &username, const QString &password)
    {
        if (owner != nullptr)
        {
            owner->onCredentialsObserved(username, password);
        }
    }

    static void notifyOutcome(SsoLoginWebView *owner, const QString &status, const QString &reason)
    {
        if (owner != nullptr)
        {
            owner->onAutoLoginOutcome(status, reason);
        }
    }

    static bool hasVisitedNonCallback(const SsoLoginWebView *owner)
    {
        return owner != nullptr && owner->hasVisitedNonCallbackUrl;
    }

    static void setVisitedNonCallback(SsoLoginWebView *owner, bool visited)
    {
        if (owner != nullptr)
        {
            owner->hasVisitedNonCallbackUrl = visited;
        }
    }

    static bool isCallbackUrl(const SsoLoginWebView *owner, const QUrl &url)
    {
        return owner != nullptr && owner->isCallbackUrl(url);
    }

    static void completeWithCallback(SsoLoginWebView *owner, const QUrl &url)
    {
        if (owner != nullptr)
        {
            owner->completeWithCallbackUrl(url);
        }
    }

    static void notifyUrlChanged(SsoLoginWebView *owner, const QUrl &url)
    {
        if (owner != nullptr)
        {
            owner->handleNativeUrlChanged(url);
        }
    }

    static void notifyPageLoadFinished(SsoLoginWebView *owner, bool ok)
    {
        if (owner != nullptr)
        {
            owner->onPageLoadFinished(ok);
        }
    }
};

@interface SsoMacScriptMessageHandler : NSObject <WKScriptMessageHandler>
@property (nonatomic, assign) SsoLoginWebView *owner;
@end

@implementation SsoMacScriptMessageHandler

- (void)userContentController:(WKUserContentController *)userContentController
      didReceiveScriptMessage:(WKScriptMessage *)message
{
    (void)userContentController;
    if (self.owner == nullptr || ![message.name isEqualToString:@"ssoBridge"])
    {
        return;
    }
    if (![message.body isKindOfClass:[NSDictionary class]])
    {
        return;
    }

    NSDictionary *dict = (NSDictionary *)message.body;
    NSString *type = [dict[@"type"] isKindOfClass:[NSString class]] ? dict[@"type"] : @"";
    if ([type isEqualToString:@"credentials"])
    {
        NSString *username = [dict[@"username"] isKindOfClass:[NSString class]] ? dict[@"username"] : @"";
        NSString *password = [dict[@"password"] isKindOfClass:[NSString class]] ? dict[@"password"] : @"";
        MacWebViewPrivate::notifyCredentials(
            self.owner,
            QString::fromNSString(username),
            QString::fromNSString(password)
        );
    }
    else if ([type isEqualToString:@"outcome"])
    {
        NSString *status = [dict[@"status"] isKindOfClass:[NSString class]] ? dict[@"status"] : @"";
        NSString *reason = [dict[@"reason"] isKindOfClass:[NSString class]] ? dict[@"reason"] : @"";
        MacWebViewPrivate::notifyOutcome(
            self.owner,
            QString::fromNSString(status),
            QString::fromNSString(reason)
        );
    }
}

@end

@interface SsoMacNavigationDelegate : NSObject <WKNavigationDelegate, WKUIDelegate>
@property (nonatomic, assign) SsoLoginWebView *owner;
@property (nonatomic, assign) MacWebViewPrivate *priv;
@end

@implementation SsoMacNavigationDelegate

- (void)webView:(WKWebView *)webView
decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction
decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler
{
    if (self.owner == nullptr || self.priv == nullptr)
    {
        decisionHandler(WKNavigationActionPolicyCancel);
        return;
    }

    if (navigationAction.targetFrame != nil && !navigationAction.targetFrame.isMainFrame)
    {
        decisionHandler(WKNavigationActionPolicyAllow);
        return;
    }

    NSURL *nsUrl = navigationAction.request.URL;
    const QUrl url = nsUrl != nil ? QUrl::fromNSURL(nsUrl) : QUrl();

    const bool isExplicit = self.priv->pendingExplicitLoad;
    self.priv->pendingExplicitLoad = false;

    const bool isRedirect = self.priv->inServerRedirect;
    self.priv->inServerRedirect = false;

    const bool isReload = (navigationAction.navigationType == WKNavigationTypeReload);
    const bool isReturnedToCallback =
        MacWebViewPrivate::hasVisitedNonCallback(self.owner) && !isExplicit && !isReload;

    if (navigationAction.targetFrame == nil)
    {
        if ((isRedirect || isReturnedToCallback) && MacWebViewPrivate::isCallbackUrl(self.owner, url))
        {
            decisionHandler(WKNavigationActionPolicyCancel);
            MacWebViewPrivate::completeWithCallback(self.owner, url);
            return;
        }
        if (!url.isEmpty() && !MacWebViewPrivate::isCallbackUrl(self.owner, url))
        {
            MacWebViewPrivate::setVisitedNonCallback(self.owner, true);
        }
        self.priv->pendingExplicitLoad = true;
        [webView loadRequest:navigationAction.request];
        decisionHandler(WKNavigationActionPolicyCancel);
        return;
    }

    if ((isRedirect || isReturnedToCallback) && MacWebViewPrivate::isCallbackUrl(self.owner, url))
    {
        decisionHandler(WKNavigationActionPolicyCancel);
        MacWebViewPrivate::completeWithCallback(self.owner, url);
        return;
    }

    if (!url.isEmpty() && !MacWebViewPrivate::isCallbackUrl(self.owner, url))
    {
        MacWebViewPrivate::setVisitedNonCallback(self.owner, true);
    }
    if (url.isValid() && url.scheme().compare(QLatin1String("about"), Qt::CaseInsensitive) != 0)
    {
        MacWebViewPrivate::notifyUrlChanged(self.owner, url);
    }
    decisionHandler(WKNavigationActionPolicyAllow);
}

- (void)webView:(WKWebView *)webView
didReceiveServerRedirectForProvisionalNavigation:(WKNavigation *)navigation
{
    (void)webView;
    (void)navigation;
    if (self.priv != nullptr)
    {
        self.priv->inServerRedirect = true;
    }
}

- (void)webView:(WKWebView *)webView didCommitNavigation:(WKNavigation *)navigation
{
    (void)navigation;
    if (self.owner == nullptr || webView.URL == nil)
    {
        return;
    }
    const QUrl url = QUrl::fromNSURL(webView.URL);
    if (!url.isEmpty() && url.scheme().compare(QLatin1String("about"), Qt::CaseInsensitive) != 0)
    {
        MacWebViewPrivate::notifyUrlChanged(self.owner, url);
    }
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    (void)navigation;
    if (self.owner == nullptr || self.priv == nullptr)
    {
        return;
    }
    self.priv->inServerRedirect = false;
    if (webView.URL != nil)
    {
        const QUrl url = QUrl::fromNSURL(webView.URL);
        if (!url.isEmpty() && url.scheme().compare(QLatin1String("about"), Qt::CaseInsensitive) != 0)
        {
            MacWebViewPrivate::notifyUrlChanged(self.owner, url);
        }
    }
    if (self.priv->testLoadState && !self.priv->testLoadState->finished)
    {
        self.priv->testLoadState->ok = true;
        self.priv->testLoadState->finished = true;
    }
    MacWebViewPrivate::notifyPageLoadFinished(self.owner, true);
}

- (void)webView:(WKWebView *)webView
didFailNavigation:(WKNavigation *)navigation
      withError:(NSError *)error
{
    (void)webView;
    (void)navigation;
    if (self.owner == nullptr || self.priv == nullptr)
    {
        return;
    }
    self.priv->inServerRedirect = false;
    if ([error.domain isEqualToString:NSURLErrorDomain] && error.code == NSURLErrorCancelled)
    {
        return;
    }
    if (self.priv->testLoadState && !self.priv->testLoadState->finished)
    {
        self.priv->testLoadState->ok = false;
        self.priv->testLoadState->finished = true;
    }
    MacWebViewPrivate::notifyPageLoadFinished(self.owner, false);
}

- (void)webView:(WKWebView *)webView
didFailProvisionalNavigation:(WKNavigation *)navigation
      withError:(NSError *)error
{
    (void)webView;
    (void)navigation;
    if (self.owner == nullptr || self.priv == nullptr)
    {
        return;
    }
    self.priv->inServerRedirect = false;
    if ([error.domain isEqualToString:NSURLErrorDomain] && error.code == NSURLErrorCancelled)
    {
        return;
    }
    if (self.priv->testLoadState && !self.priv->testLoadState->finished)
    {
        self.priv->testLoadState->ok = false;
        self.priv->testLoadState->finished = true;
    }
    MacWebViewPrivate::notifyPageLoadFinished(self.owner, false);
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView *)webView
{
    (void)webView;
    if (self.owner != nullptr)
    {
        MacWebViewPrivate::notifyPageLoadFinished(self.owner, false);
    }
}

- (WKWebView *)webView:(WKWebView *)webView
createWebViewWithConfiguration:(WKWebViewConfiguration *)configuration
           forNavigationAction:(WKNavigationAction *)navigationAction
                windowFeatures:(WKWindowFeatures *)windowFeatures
{
    (void)configuration;
    (void)windowFeatures;
    if (navigationAction.targetFrame == nil && navigationAction.request != nil && self.priv != nullptr)
    {
        self.priv->pendingExplicitLoad = true;
        [webView loadRequest:navigationAction.request];
    }
    return nil;
}

@end

void SsoLoginWebView::setupMacWebView(const QString &profileId)
{
    macPrivate = new MacWebViewPrivate;

    WKWebsiteDataStore *store = nil;
    if (@available(macOS 14.0, *))
    {
        NSUUID *uuid = deterministicStoreUuid(profileId);
        store = [WKWebsiteDataStore dataStoreForIdentifier:uuid];
    }
    if (store == nil)
    {
        store = [WKWebsiteDataStore defaultDataStore];
    }
    macPrivate->dataStore = store;

    WKUserContentController *contentController = [[WKUserContentController alloc] init];
    SsoMacScriptMessageHandler *messageHandler = [[SsoMacScriptMessageHandler alloc] init];
    messageHandler.owner = this;
    [contentController addScriptMessageHandler:messageHandler name:@"ssoBridge"];
    macPrivate->userContentController = contentController;
    macPrivate->messageHandler = messageHandler;

    WKWebViewConfiguration *config = [[WKWebViewConfiguration alloc] init];
    config.websiteDataStore = store;
    config.userContentController = contentController;

    const NSRect initialFrame = NSMakeRect(0, 0, 936, 540);
    WKWebView *webView = [[WKWebView alloc] initWithFrame:initialFrame configuration:config];
    webView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;

    SsoMacNavigationDelegate *delegate = [[SsoMacNavigationDelegate alloc] init];
    delegate.owner = this;
    delegate.priv = macPrivate;
    webView.navigationDelegate = delegate;
    webView.UIDelegate = delegate;

    macPrivate->navigationDelegate = delegate;
    macPrivate->webView = webView;

    const bool isOffscreen = isOffscreenPlatform();
    if (isOffscreen)
    {
        auto *pump = new QTimer(this);
        pump->setInterval(5);
        connect(pump, &QTimer::timeout, this, []() { pumpMacRunLoopForOffscreen(); });
        pump->start();
        macPrivate->offscreenRunLoopPump = pump;
    }
    if (!isOffscreen && ui != nullptr && ui->webViewContainer != nullptr)
    {
        QWindow *foreignWindow = QWindow::fromWinId(
            reinterpret_cast<WId>((__bridge void *)webView)
        );
        if (foreignWindow != nullptr)
        {
            QWidget *container = QWidget::createWindowContainer(foreignWindow, ui->webViewContainer);
            if (container != nullptr)
            {
                container->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
                if (ui->webViewLayout != nullptr)
                {
                    ui->webViewLayout->addWidget(container);
                }
                macPrivate->containerWidget = container;
            }
            else
            {
                delete foreignWindow;
            }
        }
    }
}

void SsoLoginWebView::destroyMacWebView()
{
    if (macPrivate == nullptr)
    {
        return;
    }

    if (macPrivate->offscreenRunLoopPump != nullptr)
    {
        macPrivate->offscreenRunLoopPump->stop();
        delete macPrivate->offscreenRunLoopPump;
        macPrivate->offscreenRunLoopPump = nullptr;
    }
    if (macPrivate->navigationDelegate != nil)
    {
        macPrivate->navigationDelegate.owner = nullptr;
        macPrivate->navigationDelegate.priv = nullptr;
    }
    if (macPrivate->messageHandler != nil)
    {
        macPrivate->messageHandler.owner = nullptr;
    }
    if (macPrivate->userContentController != nil)
    {
        [macPrivate->userContentController removeScriptMessageHandlerForName:@"ssoBridge"];
    }
    if (macPrivate->webView != nil)
    {
        [macPrivate->webView stopLoading];
        macPrivate->webView.navigationDelegate = nil;
        macPrivate->webView.UIDelegate = nil;
    }
    if (macPrivate->containerWidget != nullptr)
    {
        if (ui != nullptr && ui->webViewLayout != nullptr)
        {
            ui->webViewLayout->removeWidget(macPrivate->containerWidget);
        }
        delete macPrivate->containerWidget;
        macPrivate->containerWidget = nullptr;
    }

    macPrivate->webView = nil;
    macPrivate->userContentController = nil;
    macPrivate->dataStore = nil;
    macPrivate->navigationDelegate = nil;
    macPrivate->messageHandler = nil;
    delete macPrivate;
    macPrivate = nullptr;
}

void SsoLoginWebView::loadMacUrl(const QUrl &url)
{
    if (macPrivate == nullptr || macPrivate->webView == nil || !url.isValid())
    {
        return;
    }
    NSURL *nsUrl = url.toNSURL();
    if (nsUrl == nil)
    {
        return;
    }
    macPrivate->pendingExplicitLoad = true;
    macPrivate->inServerRedirect = false;
    [macPrivate->webView loadRequest:[NSURLRequest requestWithURL:nsUrl]];
}

void SsoLoginWebView::evaluateMacJavaScript(const QString &script)
{
    if (macPrivate == nullptr || macPrivate->webView == nil || script.isEmpty())
    {
        return;
    }
    [macPrivate->webView evaluateJavaScript:script.toNSString() completionHandler:nil];
}

void SsoLoginWebView::macGoBack()
{
    if (macPrivate != nullptr && macPrivate->webView != nil && [macPrivate->webView canGoBack])
    {
        [macPrivate->webView goBack];
    }
}

void SsoLoginWebView::macGoForward()
{
    if (macPrivate != nullptr && macPrivate->webView != nil && [macPrivate->webView canGoForward])
    {
        [macPrivate->webView goForward];
    }
}

void SsoLoginWebView::macReload()
{
    if (macPrivate != nullptr && macPrivate->webView != nil)
    {
        [macPrivate->webView reload];
    }
}

QUrl SsoLoginWebView::macCurrentUrl() const
{
    if (macPrivate == nullptr || macPrivate->webView == nil || macPrivate->webView.URL == nil)
    {
        return {};
    }
    return QUrl::fromNSURL(macPrivate->webView.URL);
}

bool SsoLoginWebView::macHasPersistentCookieStorage() const
{
    return macPrivate != nullptr
        && macPrivate->dataStore != nil
        && macPrivate->dataStore.isPersistent;
}

bool SsoLoginWebView::macLoadHtmlForTesting(const QString &html, const QUrl &baseUrl, int timeoutMs)
{
    if (macPrivate == nullptr || macPrivate->webView == nil)
    {
        return false;
    }

    auto state = std::make_shared<TestLoadState>();
    macPrivate->testLoadState = state;
    macPrivate->pendingExplicitLoad = true;
    macPrivate->inServerRedirect = false;

    if (!baseUrl.isEmpty() && !isCallbackUrl(baseUrl))
    {
        hasVisitedNonCallbackUrl = true;
    }

    NSURL *nsBaseUrl = baseUrl.isValid() ? baseUrl.toNSURL() : nil;
    [macPrivate->webView loadHTMLString:html.toNSString() baseURL:nsBaseUrl];

    QElapsedTimer timer;
    timer.start();
    const bool isOffscreen = isOffscreenPlatform();
    while (!state->finished && timer.elapsed() < timeoutMs)
    {
        if (isOffscreen)
        {
            pumpMacRunLoopForOffscreen();
        }
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(10);
    }

    if (macPrivate != nullptr && macPrivate->testLoadState == state)
    {
        macPrivate->testLoadState.reset();
    }
    return state->finished && state->ok;
}

QVariant SsoLoginWebView::macRunJavaScriptForTesting(const QString &script, int timeoutMs)
{
    if (macPrivate == nullptr || macPrivate->webView == nil)
    {
        return {};
    }

    auto state = std::make_shared<JsEvalState>();
    [macPrivate->webView evaluateJavaScript:script.toNSString()
                          completionHandler:^(id result, NSError *error) {
        (void)error;
        state->value = nsObjectToQVariant(result);
        state->finished = true;
    }];

    QElapsedTimer timer;
    timer.start();
    const bool isOffscreen = isOffscreenPlatform();
    while (!state->finished && timer.elapsed() < timeoutMs)
    {
        if (isOffscreen)
        {
            pumpMacRunLoopForOffscreen();
        }
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(10);
    }
    return state->value;
}
