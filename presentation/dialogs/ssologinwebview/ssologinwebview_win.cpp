#include "ssologinwebview.h"
#include "ui_ssologinwebview.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <WebView2.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLabel>
#include <QLayout>
#include <QMetaObject>
#include <QPointer>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>
#include <QWidget>

#include <atomic>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

namespace
{
struct WinTestLoadState
{
    bool finished = false;
    bool ok = false;
};

struct WinJsEvalState
{
    bool finished = false;
    QVariant value;
};

struct CoTaskMemDeleter
{
    void operator()(LPWSTR ptr) const noexcept
    {
        if (ptr != nullptr)
        {
            CoTaskMemFree(ptr);
        }
    }
};

using UniqueCoTaskWStr = std::unique_ptr<wchar_t, CoTaskMemDeleter>;

bool isOffscreenPlatform()
{
    return QGuiApplication::platformName().compare(QStringLiteral("offscreen"), Qt::CaseInsensitive) == 0;
}

std::wstring toStdWString(const QString &value)
{
    return value.toStdWString();
}

QString fromLPWSTR(LPWSTR ptr)
{
    UniqueCoTaskWStr guard(ptr);
    if (!guard)
    {
        return {};
    }
    return QString::fromWCharArray(guard.get());
}

QVariant parseExecuteScriptJson(LPCWSTR resultObjectAsJson)
{
    if (resultObjectAsJson == nullptr)
    {
        return {};
    }
    const QString raw = QString::fromWCharArray(resultObjectAsJson).trimmed();
    if (raw.isEmpty() || raw == QLatin1String("null") || raw == QLatin1String("undefined"))
    {
        return {};
    }

    QJsonParseError parseError;
    const QJsonDocument wrapped = QJsonDocument::fromJson(
        QByteArrayLiteral("[") + raw.toUtf8() + QByteArrayLiteral("]"),
        &parseError
    );
    if (parseError.error != QJsonParseError::NoError || !wrapped.isArray())
    {
        return {};
    }
    const QJsonArray arr = wrapped.array();
    if (arr.isEmpty())
    {
        return {};
    }
    const QJsonValue first = arr.first();
    if (first.isNull() || first.isUndefined())
    {
        return {};
    }
    return first.toVariant();
}

template <typename Interface, typename Arg1, typename Arg2, typename Fn>
class ComCallback2 final : public Interface
{
public:
    explicit ComCallback2(Fn fn)
        : fn_(std::move(fn))
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override
    {
        if (ppvObject == nullptr)
        {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == __uuidof(Interface))
        {
            *ppvObject = static_cast<Interface *>(this);
            AddRef();
            return S_OK;
        }
        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return refCount_.fetch_add(1, std::memory_order_relaxed) + 1;
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG next = refCount_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (next == 0)
        {
            delete this;
        }
        return next;
    }

    HRESULT STDMETHODCALLTYPE Invoke(Arg1 a1, Arg2 a2) override
    {
        return fn_(a1, a2);
    }

private:
    std::atomic<ULONG> refCount_{1};
    Fn fn_;
};

template <typename Interface, typename Arg1, typename Arg2, typename Fn>
Interface *makeComCallback(Fn &&fn)
{
    using DecayedFn = typename std::decay<Fn>::type;
    return new ComCallback2<Interface, Arg1, Arg2, DecayedFn>(std::forward<Fn>(fn));
}
} // namespace

struct WinWebViewState
{
    QPointer<SsoLoginWebView> owner;
    bool destroyed = false;
    bool ready = false;
    bool initFailed = false;
    bool pendingExplicitLoad = false;
    bool pendingReload = false;
    QString userDataDir;
    QUrl pendingUrl;
    QString pendingHtml;
    HWND hostHwnd = nullptr;
    ICoreWebView2Environment *environment = nullptr;
    ICoreWebView2Controller *controller = nullptr;
    ICoreWebView2 *webView = nullptr;
    EventRegistrationToken navigationStartingToken{};
    bool hasNavigationStarting = false;
    EventRegistrationToken navigationCompletedToken{};
    bool hasNavigationCompleted = false;
    EventRegistrationToken sourceChangedToken{};
    bool hasSourceChanged = false;
    EventRegistrationToken webMessageToken{};
    bool hasWebMessage = false;
    EventRegistrationToken newWindowToken{};
    bool hasNewWindow = false;
    std::shared_ptr<WinTestLoadState> testLoadState;
    QPointer<QLabel> fallbackLabel;
};

struct WinWebViewPrivate
{
    std::shared_ptr<WinWebViewState> state;
    QPointer<QObject> containerEventFilter;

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

    static bool isLoginCompleted(const SsoLoginWebView *owner)
    {
        return owner != nullptr && owner->loginCompletedEmitted;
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

    static void revealDialog(SsoLoginWebView *owner)
    {
        if (owner != nullptr)
        {
            owner->revealDialog();
        }
    }

    static void showMissingFallback(
        SsoLoginWebView *owner,
        const std::shared_ptr<WinWebViewState> &state,
        const QString &detail
    )
    {
        if (!state || state->destroyed || owner == nullptr || owner->ui == nullptr
            || owner->ui->webViewContainer == nullptr || owner->ui->webViewLayout == nullptr)
        {
            return;
        }

        if (state->fallbackLabel == nullptr)
        {
            auto *label = new QLabel(owner->ui->webViewContainer);
            label->setWordWrap(true);
            label->setAlignment(Qt::AlignCenter);
            label->setOpenExternalLinks(true);
            label->setTextInteractionFlags(Qt::TextBrowserInteraction);
            label->setText(
                QStringLiteral(
                    "<p><b>未检测到 Microsoft Edge WebView2 运行时</b></p>"
                    "<p>Windows 端 SSO 登录页面依赖系统 WebView2 组件。</p>"
                    "<p><a href=\"https://go.microsoft.com/fwlink/p/?LinkId=2124703\">"
                    "点击下载并安装 Microsoft Edge WebView2 Runtime</a></p>"
                    "<p style=\"color:#888888;font-size:12px;\">%1</p>"
                ).arg(detail.toHtmlEscaped())
            );
            owner->ui->webViewLayout->addWidget(label);
            state->fallbackLabel = label;
        }
        WinWebViewPrivate::revealDialog(owner);
    }
};

namespace
{
void syncWinBounds(const std::shared_ptr<WinWebViewState> &state)
{
    if (!state || state->destroyed || state->controller == nullptr || state->hostHwnd == nullptr)
    {
        return;
    }

    RECT bounds{};
    if (!GetClientRect(state->hostHwnd, &bounds)
        || bounds.right <= bounds.left
        || bounds.bottom <= bounds.top)
    {
        bounds = {0, 0, 936, 540};
    }
    state->controller->put_Bounds(bounds);
}

class WinContainerEventFilter final : public QObject
{
public:
    WinContainerEventFilter(std::shared_ptr<WinWebViewState> state, QObject *parent = nullptr)
        : QObject(parent)
        , state_(std::move(state))
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event != nullptr)
        {
            switch (event->type())
            {
            case QEvent::Resize:
            case QEvent::Move:
            case QEvent::Show:
            case QEvent::DevicePixelRatioChange:
                syncWinBounds(state_);
                break;
            default:
                break;
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    std::shared_ptr<WinWebViewState> state_;
};
} // namespace

void SsoLoginWebView::setupWinWebView(const QString &profileId)
{
    winPrivate = new WinWebViewPrivate;
    auto state = std::make_shared<WinWebViewState>();
    state->owner = this;
    winPrivate->state = state;

    const QString key = safeStorageKey(profileId);
    const QString userDataDir =
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
        + QStringLiteral("/webview2/") + key;
    QDir().mkpath(userDataDir);
    state->userDataDir = userDataDir;

    if (isOffscreenPlatform() || ui == nullptr || ui->webViewContainer == nullptr)
    {
        return;
    }

    ui->webViewContainer->setAttribute(Qt::WA_NativeWindow, true);
    state->hostHwnd = reinterpret_cast<HWND>(ui->webViewContainer->winId());

    auto *filter = new WinContainerEventFilter(state, ui->webViewContainer);
    ui->webViewContainer->installEventFilter(filter);
    winPrivate->containerEventFilter = filter;

    LPWSTR versionRaw = nullptr;
    const HRESULT verHr = GetAvailableCoreWebView2BrowserVersionString(nullptr, &versionRaw);
    const QString availableVersion = fromLPWSTR(versionRaw);
    if (FAILED(verHr) || availableVersion.isEmpty())
    {
        state->initFailed = true;
        qWarning() << "Microsoft Edge WebView2 Runtime not found, hr=" << Qt::hex << verHr;
        WinWebViewPrivate::showMissingFallback(
            this,
            state,
            QStringLiteral("GetAvailableCoreWebView2BrowserVersionString HRESULT: 0x%1")
                .arg(static_cast<quint32>(verHr), 8, 16, QLatin1Char('0'))
        );
        return;
    }

    const std::wstring userDataDirW = toStdWString(QDir::toNativeSeparators(userDataDir));
    auto *envHandler = makeComCallback<
        ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
        HRESULT,
        ICoreWebView2Environment *>(
        [state](HRESULT hr, ICoreWebView2Environment *env) -> HRESULT
        {
            if (state->destroyed || state->owner == nullptr)
            {
                return S_OK;
            }
            if (FAILED(hr) || env == nullptr)
            {
                state->initFailed = true;
                qWarning() << "CreateCoreWebView2EnvironmentWithOptions failed, hr=" << Qt::hex << hr;
                WinWebViewPrivate::showMissingFallback(
                    state->owner,
                    state,
                    QStringLiteral("CreateEnvironment HRESULT: 0x%1")
                        .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'))
                );
                return S_OK;
            }

            env->AddRef();
            state->environment = env;

            auto *ctrlHandler = makeComCallback<
                ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
                HRESULT,
                ICoreWebView2Controller *>(
                [state](HRESULT ctrlHr, ICoreWebView2Controller *ctrl) -> HRESULT
                {
                    if (state->destroyed || state->owner == nullptr)
                    {
                        if (ctrl != nullptr)
                        {
                            ctrl->Close();
                        }
                        return S_OK;
                    }
                    if (FAILED(ctrlHr) || ctrl == nullptr)
                    {
                        state->initFailed = true;
                        qWarning() << "CreateCoreWebView2Controller failed, hr=" << Qt::hex << ctrlHr;
                        WinWebViewPrivate::showMissingFallback(
                            state->owner,
                            state,
                            QStringLiteral("CreateController HRESULT: 0x%1")
                                .arg(static_cast<quint32>(ctrlHr), 8, 16, QLatin1Char('0'))
                        );
                        return S_OK;
                    }

                    ctrl->AddRef();
                    state->controller = ctrl;

                    ICoreWebView2 *webView = nullptr;
                    const HRESULT getWvHr = ctrl->get_CoreWebView2(&webView);
                    if (FAILED(getWvHr) || webView == nullptr)
                    {
                        state->initFailed = true;
                        qWarning() << "get_CoreWebView2 failed, hr=" << Qt::hex << getWvHr;
                        return S_OK;
                    }
                    state->webView = webView;

                    syncWinBounds(state);
                    ctrl->put_IsVisible(TRUE);

                    auto *navStartingHandler = makeComCallback<
                        ICoreWebView2NavigationStartingEventHandler,
                        ICoreWebView2 *,
                        ICoreWebView2NavigationStartingEventArgs *>(
                        [state](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) -> HRESULT
                        {
                            if (state->destroyed || state->owner == nullptr || args == nullptr)
                            {
                                return S_OK;
                            }

                            LPWSTR rawUri = nullptr;
                            args->get_Uri(&rawUri);
                            const QString uriStr = fromLPWSTR(rawUri);
                            const QUrl url(uriStr);

                            BOOL isRedirected = FALSE;
                            args->get_IsRedirected(&isRedirected);

                            const bool isExplicit = state->pendingExplicitLoad;
                            state->pendingExplicitLoad = false;

                            const bool isReload = state->pendingReload;
                            const bool isReturnedToCallback =
                                WinWebViewPrivate::hasVisitedNonCallback(state->owner)
                                && !isExplicit
                                && !isReload;

                            if ((isRedirected == TRUE || isReturnedToCallback)
                                && WinWebViewPrivate::isCallbackUrl(state->owner, url))
                            {
                                args->put_Cancel(TRUE);
                                QPointer<SsoLoginWebView> owner = state->owner;
                                QMetaObject::invokeMethod(
                                    owner,
                                    [owner, url]()
                                    {
                                        if (owner != nullptr)
                                        {
                                            WinWebViewPrivate::completeWithCallback(owner, url);
                                        }
                                    },
                                    Qt::QueuedConnection
                                );
                                return S_OK;
                            }

                            if (!url.isEmpty() && !WinWebViewPrivate::isCallbackUrl(state->owner, url))
                            {
                                WinWebViewPrivate::setVisitedNonCallback(state->owner, true);
                            }
                            if (url.isValid()
                                && url.scheme().compare(QLatin1String("about"), Qt::CaseInsensitive) != 0)
                            {
                                WinWebViewPrivate::notifyUrlChanged(state->owner, url);
                            }
                            return S_OK;
                        }
                    );
                    if (SUCCEEDED(webView->add_NavigationStarting(navStartingHandler, &state->navigationStartingToken)))
                    {
                        state->hasNavigationStarting = true;
                    }
                    navStartingHandler->Release();

                    auto *sourceChangedHandler = makeComCallback<
                        ICoreWebView2SourceChangedEventHandler,
                        ICoreWebView2 *,
                        ICoreWebView2SourceChangedEventArgs *>(
                        [state](ICoreWebView2 *sender, ICoreWebView2SourceChangedEventArgs *) -> HRESULT
                        {
                            if (state->destroyed || state->owner == nullptr || sender == nullptr)
                            {
                                return S_OK;
                            }
                            LPWSTR rawUri = nullptr;
                            sender->get_Source(&rawUri);
                            const QUrl url(fromLPWSTR(rawUri));
                            if (!url.isEmpty()
                                && url.scheme().compare(QLatin1String("about"), Qt::CaseInsensitive) != 0)
                            {
                                WinWebViewPrivate::notifyUrlChanged(state->owner, url);
                            }
                            return S_OK;
                        }
                    );
                    if (SUCCEEDED(webView->add_SourceChanged(sourceChangedHandler, &state->sourceChangedToken)))
                    {
                        state->hasSourceChanged = true;
                    }
                    sourceChangedHandler->Release();

                    auto *navCompletedHandler = makeComCallback<
                        ICoreWebView2NavigationCompletedEventHandler,
                        ICoreWebView2 *,
                        ICoreWebView2NavigationCompletedEventArgs *>(
                        [state](ICoreWebView2 *sender, ICoreWebView2NavigationCompletedEventArgs *args) -> HRESULT
                        {
                            if (state->destroyed || state->owner == nullptr || args == nullptr)
                            {
                                return S_OK;
                            }
                            state->pendingReload = false;

                            BOOL isSuccess = FALSE;
                            args->get_IsSuccess(&isSuccess);
                            COREWEBVIEW2_WEB_ERROR_STATUS errStatus = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                            args->get_WebErrorStatus(&errStatus);

                            if (isSuccess == FALSE
                                && (errStatus == COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED
                                    || WinWebViewPrivate::isLoginCompleted(state->owner)))
                            {
                                return S_OK;
                            }

                            if (sender != nullptr)
                            {
                                LPWSTR rawUri = nullptr;
                                sender->get_Source(&rawUri);
                                const QUrl url(fromLPWSTR(rawUri));
                                if (!url.isEmpty()
                                    && url.scheme().compare(QLatin1String("about"), Qt::CaseInsensitive) != 0)
                                {
                                    WinWebViewPrivate::notifyUrlChanged(state->owner, url);
                                }
                            }

                            const bool ok = (isSuccess == TRUE);
                            if (state->testLoadState && !state->testLoadState->finished)
                            {
                                state->testLoadState->ok = ok;
                                state->testLoadState->finished = true;
                            }
                            WinWebViewPrivate::notifyPageLoadFinished(state->owner, ok);
                            return S_OK;
                        }
                    );
                    if (SUCCEEDED(webView->add_NavigationCompleted(navCompletedHandler, &state->navigationCompletedToken)))
                    {
                        state->hasNavigationCompleted = true;
                    }
                    navCompletedHandler->Release();

                    auto *webMessageHandler = makeComCallback<
                        ICoreWebView2WebMessageReceivedEventHandler,
                        ICoreWebView2 *,
                        ICoreWebView2WebMessageReceivedEventArgs *>(
                        [state](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) -> HRESULT
                        {
                            if (state->destroyed || state->owner == nullptr || args == nullptr)
                            {
                                return S_OK;
                            }
                            LPWSTR rawJson = nullptr;
                            if (FAILED(args->get_WebMessageAsJson(&rawJson)))
                            {
                                return S_OK;
                            }
                            const QString jsonStr = fromLPWSTR(rawJson);
                            const QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toUtf8());
                            if (!doc.isObject())
                            {
                                return S_OK;
                            }
                            const QJsonObject obj = doc.object();
                            const QString type = obj.value(QStringLiteral("type")).toString();
                            if (type == QLatin1String("credentials"))
                            {
                                WinWebViewPrivate::notifyCredentials(
                                    state->owner,
                                    obj.value(QStringLiteral("username")).toString(),
                                    obj.value(QStringLiteral("password")).toString()
                                );
                            }
                            else if (type == QLatin1String("outcome"))
                            {
                                WinWebViewPrivate::notifyOutcome(
                                    state->owner,
                                    obj.value(QStringLiteral("status")).toString(),
                                    obj.value(QStringLiteral("reason")).toString()
                                );
                            }
                            return S_OK;
                        }
                    );
                    if (SUCCEEDED(webView->add_WebMessageReceived(webMessageHandler, &state->webMessageToken)))
                    {
                        state->hasWebMessage = true;
                    }
                    webMessageHandler->Release();

                    auto *newWindowHandler = makeComCallback<
                        ICoreWebView2NewWindowRequestedEventHandler,
                        ICoreWebView2 *,
                        ICoreWebView2NewWindowRequestedEventArgs *>(
                        [state](ICoreWebView2 *sender, ICoreWebView2NewWindowRequestedEventArgs *args) -> HRESULT
                        {
                            if (state->destroyed || state->owner == nullptr || args == nullptr)
                            {
                                return S_OK;
                            }
                            LPWSTR rawUri = nullptr;
                            args->get_Uri(&rawUri);
                            const QString uriStr = fromLPWSTR(rawUri);
                            const QUrl url(uriStr);
                            args->put_Handled(TRUE);

                            if (WinWebViewPrivate::isCallbackUrl(state->owner, url)
                                && WinWebViewPrivate::hasVisitedNonCallback(state->owner))
                            {
                                QPointer<SsoLoginWebView> owner = state->owner;
                                QMetaObject::invokeMethod(
                                    owner,
                                    [owner, url]()
                                    {
                                        if (owner != nullptr)
                                        {
                                            WinWebViewPrivate::completeWithCallback(owner, url);
                                        }
                                    },
                                    Qt::QueuedConnection
                                );
                                return S_OK;
                            }

                            if (sender != nullptr && url.isValid())
                            {
                                state->pendingExplicitLoad = true;
                                state->pendingReload = false;
                                const std::wstring wUrl = toStdWString(uriStr);
                                sender->Navigate(wUrl.c_str());
                            }
                            return S_OK;
                        }
                    );
                    if (SUCCEEDED(webView->add_NewWindowRequested(newWindowHandler, &state->newWindowToken)))
                    {
                        state->hasNewWindow = true;
                    }
                    newWindowHandler->Release();

                    state->ready = true;
                    if (!state->pendingHtml.isEmpty())
                    {
                        const QString html = std::exchange(state->pendingHtml, QString());
                        const std::wstring wHtml = toStdWString(html);
                        state->pendingExplicitLoad = true;
                        state->pendingReload = false;
                        webView->NavigateToString(wHtml.c_str());
                    }
                    else if (state->pendingUrl.isValid())
                    {
                        const QUrl url = std::exchange(state->pendingUrl, QUrl());
                        if (state->owner != nullptr)
                        {
                            state->owner->loadWinUrl(url);
                        }
                    }
                    return S_OK;
                }
            );

            const HRESULT ctrlCallHr = env->CreateCoreWebView2Controller(state->hostHwnd, ctrlHandler);
            ctrlHandler->Release();
            if (FAILED(ctrlCallHr))
            {
                state->initFailed = true;
                qWarning() << "CreateCoreWebView2Controller call failed, hr=" << Qt::hex << ctrlCallHr;
                WinWebViewPrivate::showMissingFallback(
                    state->owner,
                    state,
                    QStringLiteral("CreateCoreWebView2Controller HRESULT: 0x%1")
                        .arg(static_cast<quint32>(ctrlCallHr), 8, 16, QLatin1Char('0'))
                );
            }
            return S_OK;
        }
    );

    const HRESULT envCallHr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr,
        userDataDirW.c_str(),
        nullptr,
        envHandler
    );
    envHandler->Release();
    if (FAILED(envCallHr))
    {
        state->initFailed = true;
        qWarning() << "CreateCoreWebView2EnvironmentWithOptions call failed, hr=" << Qt::hex << envCallHr;
        WinWebViewPrivate::showMissingFallback(
            this,
            state,
            QStringLiteral("CreateCoreWebView2EnvironmentWithOptions HRESULT: 0x%1")
                .arg(static_cast<quint32>(envCallHr), 8, 16, QLatin1Char('0'))
        );
    }
}

void SsoLoginWebView::destroyWinWebView()
{
    if (winPrivate == nullptr)
    {
        return;
    }

    const std::shared_ptr<WinWebViewState> state = winPrivate->state;
    if (winPrivate->containerEventFilter != nullptr && ui != nullptr && ui->webViewContainer != nullptr)
    {
        ui->webViewContainer->removeEventFilter(winPrivate->containerEventFilter);
        delete winPrivate->containerEventFilter;
        winPrivate->containerEventFilter = nullptr;
    }

    if (state)
    {
        state->destroyed = true;
        state->owner = nullptr;

        if (state->webView != nullptr)
        {
            if (state->hasNavigationStarting)
            {
                state->webView->remove_NavigationStarting(state->navigationStartingToken);
                state->hasNavigationStarting = false;
            }
            if (state->hasSourceChanged)
            {
                state->webView->remove_SourceChanged(state->sourceChangedToken);
                state->hasSourceChanged = false;
            }
            if (state->hasNavigationCompleted)
            {
                state->webView->remove_NavigationCompleted(state->navigationCompletedToken);
                state->hasNavigationCompleted = false;
            }
            if (state->hasWebMessage)
            {
                state->webView->remove_WebMessageReceived(state->webMessageToken);
                state->hasWebMessage = false;
            }
            if (state->hasNewWindow)
            {
                state->webView->remove_NewWindowRequested(state->newWindowToken);
                state->hasNewWindow = false;
            }
            state->webView->Release();
            state->webView = nullptr;
        }
        if (state->controller != nullptr)
        {
            state->controller->Close();
            state->controller->Release();
            state->controller = nullptr;
        }
        if (state->environment != nullptr)
        {
            state->environment->Release();
            state->environment = nullptr;
        }
    }

    delete winPrivate;
    winPrivate = nullptr;
}

void SsoLoginWebView::loadWinUrl(const QUrl &url)
{
    if (winPrivate == nullptr || !winPrivate->state || !url.isValid())
    {
        return;
    }

    const std::shared_ptr<WinWebViewState> &state = winPrivate->state;
    if (!state->ready || state->webView == nullptr)
    {
        state->pendingUrl = url;
        state->pendingHtml.clear();
        return;
    }

    state->pendingExplicitLoad = true;
    state->pendingReload = false;
    const std::wstring wUrl = toStdWString(url.toString());
    state->webView->Navigate(wUrl.c_str());
}

void SsoLoginWebView::evaluateWinJavaScript(const QString &script)
{
    if (winPrivate == nullptr || !winPrivate->state || !winPrivate->state->ready
        || winPrivate->state->webView == nullptr || script.isEmpty())
    {
        return;
    }
    const std::wstring wScript = toStdWString(script);
    winPrivate->state->webView->ExecuteScript(wScript.c_str(), nullptr);
}

void SsoLoginWebView::winGoBack()
{
    if (winPrivate == nullptr || !winPrivate->state || !winPrivate->state->ready
        || winPrivate->state->webView == nullptr)
    {
        return;
    }
    BOOL canGoBack = FALSE;
    if (SUCCEEDED(winPrivate->state->webView->get_CanGoBack(&canGoBack)) && canGoBack == TRUE)
    {
        winPrivate->state->webView->GoBack();
    }
}

void SsoLoginWebView::winGoForward()
{
    if (winPrivate == nullptr || !winPrivate->state || !winPrivate->state->ready
        || winPrivate->state->webView == nullptr)
    {
        return;
    }
    BOOL canGoForward = FALSE;
    if (SUCCEEDED(winPrivate->state->webView->get_CanGoForward(&canGoForward)) && canGoForward == TRUE)
    {
        winPrivate->state->webView->GoForward();
    }
}

void SsoLoginWebView::winReload()
{
    if (winPrivate == nullptr || !winPrivate->state || !winPrivate->state->ready
        || winPrivate->state->webView == nullptr)
    {
        return;
    }
    winPrivate->state->pendingReload = true;
    winPrivate->state->webView->Reload();
}

QUrl SsoLoginWebView::winCurrentUrl() const
{
    if (winPrivate == nullptr || !winPrivate->state)
    {
        return {};
    }
    const std::shared_ptr<WinWebViewState> &state = winPrivate->state;
    if (!state->ready || state->webView == nullptr)
    {
        return state->pendingUrl;
    }
    LPWSTR rawUri = nullptr;
    if (FAILED(state->webView->get_Source(&rawUri)))
    {
        return {};
    }
    return QUrl(fromLPWSTR(rawUri));
}

bool SsoLoginWebView::winHasPersistentCookieStorage() const
{
    return winPrivate != nullptr
        && winPrivate->state != nullptr
        && !winPrivate->state->userDataDir.isEmpty();
}

bool SsoLoginWebView::winLoadHtmlForTesting(const QString &html, const QUrl &baseUrl, int timeoutMs)
{
    if (winPrivate == nullptr || !winPrivate->state || isOffscreenPlatform())
    {
        return false;
    }

    const std::shared_ptr<WinWebViewState> state = winPrivate->state;
    QElapsedTimer timer;
    timer.start();

    while (!state->ready && !state->initFailed && timer.elapsed() < timeoutMs)
    {
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(10);
    }
    if (!state->ready || state->webView == nullptr)
    {
        return false;
    }

    auto loadState = std::make_shared<WinTestLoadState>();
    state->testLoadState = loadState;
    state->pendingExplicitLoad = true;
    state->pendingReload = false;

    if (!baseUrl.isEmpty() && !isCallbackUrl(baseUrl))
    {
        hasVisitedNonCallbackUrl = true;
    }

    const std::wstring wHtml = toStdWString(html);
    state->webView->NavigateToString(wHtml.c_str());

    while (!loadState->finished && timer.elapsed() < timeoutMs)
    {
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(10);
    }

    if (state->testLoadState == loadState)
    {
        state->testLoadState.reset();
    }
    return loadState->finished && loadState->ok;
}

QVariant SsoLoginWebView::winRunJavaScriptForTesting(const QString &script, int timeoutMs)
{
    if (winPrivate == nullptr || !winPrivate->state || isOffscreenPlatform())
    {
        return {};
    }

    const std::shared_ptr<WinWebViewState> state = winPrivate->state;
    QElapsedTimer timer;
    timer.start();

    while (!state->ready && !state->initFailed && timer.elapsed() < timeoutMs)
    {
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(10);
    }
    if (!state->ready || state->webView == nullptr)
    {
        return {};
    }

    auto evalState = std::make_shared<WinJsEvalState>();
    auto *handler = makeComCallback<
        ICoreWebView2ExecuteScriptCompletedHandler,
        HRESULT,
        LPCWSTR>(
        [evalState](HRESULT hr, LPCWSTR resultObjectAsJson) -> HRESULT
        {
            if (SUCCEEDED(hr))
            {
                evalState->value = parseExecuteScriptJson(resultObjectAsJson);
            }
            evalState->finished = true;
            return S_OK;
        }
    );

    const std::wstring wScript = toStdWString(script);
    const HRESULT execHr = state->webView->ExecuteScript(wScript.c_str(), handler);
    handler->Release();
    if (FAILED(execHr))
    {
        return {};
    }

    while (!evalState->finished && timer.elapsed() < timeoutMs)
    {
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(10);
    }
    return evalState->value;
}
