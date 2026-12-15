#include "ssologinwebview.h"
#include "ui_ssologinwebview.h"

#include "infrastructure/platform/macappintegration.h"

#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLayout>
#include <QLineEdit>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QUrl>

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
#include <QWebChannel>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWebEngineView>
#include <QtWebEngineCore>
#include <memory>
#endif

namespace
{
#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
QString loadWebChannelScript()
{
    static const QString cached = []()
    {
        QFile file(QStringLiteral(":/qtwebchannel/qwebchannel.js"));
        if (!file.open(QIODevice::ReadOnly))
        {
            qWarning() << "Failed to open :/qtwebchannel/qwebchannel.js";
            return QString();
        }
        return QString::fromUtf8(file.readAll());
    }();
    return cached;
}
#endif

QString encodeJsonConfigForJs(
    const QString &username,
    const QString &password,
    bool autoFillEnabled,
    bool allowAutoSubmit,
    bool autoLoginEnabled
)
{
    QJsonObject config;
    config.insert(QStringLiteral("username"), username);
    config.insert(QStringLiteral("password"), password);
    config.insert(QStringLiteral("autoFill"), autoFillEnabled);
    config.insert(QStringLiteral("allowAutoSubmit"), allowAutoSubmit);
    config.insert(QStringLiteral("autoLoginEnabled"), autoLoginEnabled);

    QString json = QString::fromUtf8(QJsonDocument(config).toJson(QJsonDocument::Compact));
    json.replace(QStringLiteral("<"), QStringLiteral("\\u003c"));
    json.replace(QChar(0x2028), QStringLiteral("\\u2028"));
    json.replace(QChar(0x2029), QStringLiteral("\\u2029"));
    return json;
}
} // namespace

SsoWebBridge::SsoWebBridge(QObject *parent)
    : QObject(parent)
{
}

void SsoWebBridge::onCredentialsObserved(const QString &username, const QString &password)
{
    emit credentialsObserved(username, password);
}

void SsoWebBridge::onAutoLoginOutcome(const QString &status, const QString &reason)
{
    emit autoLoginOutcome(status, reason);
}

QString SsoLoginWebView::safeStorageKey(const QString &profileId)
{
    QString key = profileId.isEmpty() ? QStringLiteral("default") : profileId;
    key.replace(QRegularExpression("[^A-Za-z0-9_-]"), "_");
    return key;
}

SsoLoginWebView::SsoLoginWebView(QWidget *parent, const QString &profileId)
    : QDialog(parent)
    , ui(new Ui::SsoLoginWebView)
#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
    , webChannel(new QWebChannel(this))
    , webBridge(new SsoWebBridge(this))
#endif
    , silentFallbackTimer(new QTimer(this))
{
    ui->setupUi(this);

    setAttribute(Qt::WA_DeleteOnClose);
    setModal(true);

    if (layout() != nullptr)
    {
        layout()->activate();
    }
    if (ui->webViewContainer->width() <= 0 || ui->webViewContainer->height() <= 0)
    {
        ui->webViewContainer->resize(936, 540);
    }

    silentFallbackTimer->setSingleShot(true);

#if defined(Q_OS_MACOS)
    setupMacWebView(profileId);
#elif defined(Q_OS_WIN)
    setupWinWebView(profileId);
#else
    webEngineView = new QWebEngineView(ui->webViewContainer);
    webEngineView->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    if (ui->webViewLayout != nullptr)
    {
        ui->webViewLayout->addWidget(webEngineView);
    }
    if (webEngineView->width() <= 0 || webEngineView->height() <= 0)
    {
        webEngineView->resize(936, 540);
    }
    webChannel->registerObject(QStringLiteral("ssoBridge"), webBridge);
    setupProfilePage(profileId);
#endif

    setupConnections();
}

SsoLoginWebView::~SsoLoginWebView()
{
    if (silentFallbackTimer != nullptr)
    {
        silentFallbackTimer->stop();
    }
#if defined(Q_OS_MACOS)
    destroyMacWebView();
    delete ui;
    ui = nullptr;
#elif defined(Q_OS_WIN)
    destroyWinWebView();
    delete ui;
    ui = nullptr;
#else
    if (webEnginePage != nullptr)
    {
        webEnginePage->setWebChannel(nullptr);
        delete webEnginePage;
        webEnginePage = nullptr;
    }
    delete ui;
    ui = nullptr;
    if (webEngineProfile != nullptr)
    {
        delete webEngineProfile;
        webEngineProfile = nullptr;
    }
#endif
}

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
void SsoLoginWebView::setupProfilePage(const QString &profileId)
{
    const QString key = safeStorageKey(profileId);
    const QString basePath =
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
        + "/webengine/" + key;
    QDir().mkpath(basePath);

    webEngineProfile = new QWebEngineProfile(QStringLiteral("xtrust_") + key);
    webEngineProfile->setPersistentStoragePath(basePath + "/storage");
    webEngineProfile->setCachePath(basePath + "/cache");
    webEngineProfile->setPersistentCookiesPolicy(QWebEngineProfile::ForcePersistentCookies);

    webEnginePage = new QWebEnginePage(webEngineProfile);
    webEnginePage->setWebChannel(webChannel, QWebEngineScript::ApplicationWorld);
    webEngineView->setPage(webEnginePage);
}
#endif

void SsoLoginWebView::setupConnections()
{
    connect(ui->dialogButtonBox, &QDialogButtonBox::rejected, this, &SsoLoginWebView::reject);
    connect(silentFallbackTimer, &QTimer::timeout, this, &SsoLoginWebView::revealDialog);

#if defined(Q_OS_MACOS)
    connect(ui->backButton, &QToolButton::clicked, this, [this]() { macGoBack(); });
    connect(ui->forwardButton, &QToolButton::clicked, this, [this]() { macGoForward(); });
    connect(ui->reloadButton, &QToolButton::clicked, this, [this]() { macReload(); });
    connect(ui->addressLineEdit, &QLineEdit::returnPressed, this, [this]()
    {
        const QUrl target = QUrl::fromUserInput(ui->addressLineEdit->text());
        loadMacUrl(target);
    });
#elif defined(Q_OS_WIN)
    connect(ui->backButton, &QToolButton::clicked, this, [this]() { winGoBack(); });
    connect(ui->forwardButton, &QToolButton::clicked, this, [this]() { winGoForward(); });
    connect(ui->reloadButton, &QToolButton::clicked, this, [this]() { winReload(); });
    connect(ui->addressLineEdit, &QLineEdit::returnPressed, this, [this]()
    {
        const QUrl target = QUrl::fromUserInput(ui->addressLineEdit->text());
        loadWinUrl(target);
    });
#else
    connect(ui->backButton, &QToolButton::clicked, webEngineView, &QWebEngineView::back);
    connect(ui->forwardButton, &QToolButton::clicked, webEngineView, &QWebEngineView::forward);
    connect(ui->reloadButton, &QToolButton::clicked, webEngineView, &QWebEngineView::reload);

    connect(webBridge, &SsoWebBridge::credentialsObserved, this, &SsoLoginWebView::onCredentialsObserved);
    connect(webBridge, &SsoWebBridge::autoLoginOutcome, this, &SsoLoginWebView::onAutoLoginOutcome);

    connect(ui->addressLineEdit, &QLineEdit::returnPressed, this, [this]()
    {
        const QUrl target = QUrl::fromUserInput(ui->addressLineEdit->text());
        webEngineView->load(target);
    });

    connect(webEngineView, &QWebEngineView::urlChanged, this, [this](const QUrl &url)
    {
        ui->addressLineEdit->setText(url.toString());
        if (!url.isEmpty() && !isCallbackUrl(url))
        {
            hasVisitedNonCallbackUrl = true;
        }
    });

    connect(webEnginePage, &QWebEnginePage::loadFinished, this, &SsoLoginWebView::onPageLoadFinished);

    connect(webEnginePage, &QWebEnginePage::navigationRequested, this,
            [this](QWebEngineNavigationRequest &request) {
                const bool isRedirect =
                    request.navigationType() == QWebEngineNavigationRequest::NavigationType::RedirectNavigation;
                const bool isReturnedToCallback =
                    hasVisitedNonCallbackUrl
                    && request.navigationType() != QWebEngineNavigationRequest::NavigationType::TypedNavigation
                    && request.navigationType() != QWebEngineNavigationRequest::NavigationType::ReloadNavigation;

                if ((isRedirect || isReturnedToCallback) && isCallbackUrl(request.url()))
                {
                    request.reject();
                    completeWithCallbackUrl(request.url());
                }
                else
                {
                    if (!request.url().isEmpty() && !isCallbackUrl(request.url()))
                    {
                        hasVisitedNonCallbackUrl = true;
                    }
                    request.accept();
                }
            });
#endif
}

void SsoLoginWebView::setInitialUrl(const QUrl &url)
{
    if (!url.isEmpty())
    {
        ui->addressLineEdit->setText(url.toString());
#if defined(Q_OS_MACOS)
        loadMacUrl(url);
#elif defined(Q_OS_WIN)
        loadWinUrl(url);
#else
        webEngineView->load(url);
#endif
    }
}

void SsoLoginWebView::setCallbackServerUrl(const QUrl &url)
{
    callbackServerUrl = url;
}

void SsoLoginWebView::setAutoLoginConfig(
    const QString &username,
    const QString &password,
    bool autoLogin,
    bool silent
)
{
    savedUsername = username;
    savedPassword = password;
    autoLoginEnabled = autoLogin;
    silentAutoLogin = silent;
    ui->rememberCredentialsCheckBox->setChecked(autoLogin);
}

void SsoLoginWebView::startLogin()
{
    if (loginCompletedEmitted)
    {
        return;
    }

    if (silentAutoLogin)
    {
        if (silentFallbackTimer != nullptr)
        {
            silentFallbackTimer->start(silentFallbackTimeoutMs);
        }
    }
    else
    {
        revealDialog();
    }
}

void SsoLoginWebView::setRememberCredentialsChecked(bool checked)
{
    ui->rememberCredentialsCheckBox->setChecked(checked);
}

bool SsoLoginWebView::isRememberCredentialsChecked() const
{
    return ui->rememberCredentialsCheckBox->isChecked();
}

bool SsoLoginWebView::isAutoLoginEnabled() const
{
    return autoLoginEnabled;
}

bool SsoLoginWebView::isSilentAutoLoginEnabled() const
{
    return silentAutoLogin;
}

QString SsoLoginWebView::autoLoginUsername() const
{
    return savedUsername;
}

bool SsoLoginWebView::hasAutoSubmittedOnce() const
{
    return autoSubmittedOnce;
}

bool SsoLoginWebView::isSilentFallbackTimerActive() const
{
    return silentFallbackTimer != nullptr && silentFallbackTimer->isActive();
}

void SsoLoginWebView::setSilentFallbackTimeoutMs(int timeoutMs)
{
    silentFallbackTimeoutMs = qMax(50, timeoutMs);
}

bool SsoLoginWebView::hasPersistentCookieStorage() const
{
#if defined(Q_OS_MACOS)
    return macHasPersistentCookieStorage();
#elif defined(Q_OS_WIN)
    return winHasPersistentCookieStorage();
#else
    return webEngineProfile != nullptr
        && webEngineProfile->persistentCookiesPolicy() == QWebEngineProfile::ForcePersistentCookies;
#endif
}

bool SsoLoginWebView::loadHtmlForTesting(const QString &html, const QUrl &baseUrl, int timeoutMs)
{
#if defined(Q_OS_MACOS)
    return macLoadHtmlForTesting(html, baseUrl, timeoutMs);
#elif defined(Q_OS_WIN)
    return winLoadHtmlForTesting(html, baseUrl, timeoutMs);
#else
    if (webEnginePage == nullptr)
    {
        return false;
    }
    bool finished = false;
    bool loaded = false;
    QMetaObject::Connection conn = connect(
        webEnginePage,
        &QWebEnginePage::loadFinished,
        this,
        [&](bool ok)
        {
            loaded = ok;
            finished = true;
        }
    );
    webEnginePage->setHtml(html, baseUrl);
    QElapsedTimer timer;
    timer.start();
    while (!finished && timer.elapsed() < timeoutMs)
    {
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(10);
    }
    disconnect(conn);
    return finished && loaded;
#endif
}

QVariant SsoLoginWebView::runJavaScriptForTesting(const QString &script, int timeoutMs)
{
#if defined(Q_OS_MACOS)
    return macRunJavaScriptForTesting(script, timeoutMs);
#elif defined(Q_OS_WIN)
    return winRunJavaScriptForTesting(script, timeoutMs);
#else
    if (webEnginePage == nullptr)
    {
        return {};
    }
    struct EvalState
    {
        bool finished = false;
        QVariant result;
    };
    auto state = std::make_shared<EvalState>();
    webEnginePage->runJavaScript(script, QWebEngineScript::MainWorld, [state](const QVariant &value)
    {
        state->result = value;
        state->finished = true;
    });
    QElapsedTimer timer;
    timer.start();
    while (!state->finished && timer.elapsed() < timeoutMs)
    {
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(10);
    }
    return state->result;
#endif
}

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
QWebEngineProfile *SsoLoginWebView::profile() const
{
    return webEngineProfile;
}

QWebEnginePage *SsoLoginWebView::page() const
{
    return webEnginePage;
}
#else
void SsoLoginWebView::handleNativeUrlChanged(const QUrl &url)
{
    if (ui != nullptr && ui->addressLineEdit != nullptr)
    {
        ui->addressLineEdit->setText(url.toString());
    }
    if (!url.isEmpty() && !isCallbackUrl(url))
    {
        hasVisitedNonCallbackUrl = true;
    }
}
#endif

void SsoLoginWebView::onPageLoadFinished(bool ok)
{
    if (loginCompletedEmitted)
    {
        return;
    }

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
    if (webEnginePage == nullptr)
    {
        return;
    }
#endif

    if (!ok)
    {
        revealDialog();
        return;
    }

    const bool hasCredentials = !savedUsername.isEmpty() && !savedPassword.isEmpty();
    const bool canAutoFill = autoLoginEnabled && hasCredentials && !autoSubmittedOnce && !autoSubmitBlocked;
    const QString autoScript = buildAutoLoginScript(
        canAutoFill ? savedUsername : QString(),
        canAutoFill ? savedPassword : QString(),
        canAutoFill,
        canAutoFill,
        autoLoginEnabled
    );

#if defined(Q_OS_MACOS)
    evaluateMacJavaScript(autoScript);
#elif defined(Q_OS_WIN)
    evaluateWinJavaScript(autoScript);
#else
    const QString webChannelJs = loadWebChannelScript();
    QString fullScript;
    if (!webChannelJs.isEmpty())
    {
        fullScript = QStringLiteral(
            "if (typeof QWebChannel === 'undefined') {\n%1\n}\n%2"
        ).arg(webChannelJs, autoScript);
    }
    else
    {
        fullScript = autoScript;
    }

    webEnginePage->runJavaScript(fullScript, QWebEngineScript::ApplicationWorld);
#endif
}

void SsoLoginWebView::onCredentialsObserved(const QString &username, const QString &password)
{
    if (!username.isEmpty() && !password.isEmpty())
    {
        capturedUsername = username;
        capturedPassword = password;
    }
}

void SsoLoginWebView::onAutoLoginOutcome(const QString &status, const QString &reason)
{
    Q_UNUSED(reason);
    if (loginCompletedEmitted)
    {
        return;
    }

    if (status == QLatin1String("submitted"))
    {
        autoSubmittedOnce = true;
    }
    else if (status == QLatin1String("blocked"))
    {
        autoSubmitBlocked = true;
        revealDialog();
    }
    else if (status == QLatin1String("manual_required"))
    {
        revealDialog();
    }
}

void SsoLoginWebView::completeWithCallbackUrl(const QUrl &url)
{
    if (loginCompletedEmitted)
    {
        return;
    }
    loginCompletedEmitted = true;

    if (silentFallbackTimer != nullptr)
    {
        silentFallbackTimer->stop();
    }

    if (!url.isEmpty()
        && isRememberCredentialsChecked()
        && !capturedUsername.isEmpty()
        && !capturedPassword.isEmpty())
    {
        emit credentialsCaptured(capturedUsername, capturedPassword);
    }

    emit loginCompleted(url.toString());

    if (isVisible())
    {
        close();
    }
    else if (testAttribute(Qt::WA_DeleteOnClose))
    {
        deleteLater();
    }
}

void SsoLoginWebView::revealDialog()
{
    if (loginCompletedEmitted)
    {
        return;
    }
    if (silentFallbackTimer != nullptr)
    {
        silentFallbackTimer->stop();
    }
    if (!isVisible())
    {
        show();
    }
    raise();
    activateWindow();
    MacAppIntegration::activateApplication();
}

QString SsoLoginWebView::buildAutoLoginScript(
    const QString &username,
    const QString &password,
    bool autoFillEnabled,
    bool allowAutoSubmit,
    bool autoLoginEnabled
)
{
    const QString encodedConfig = encodeJsonConfigForJs(
        username,
        password,
        autoFillEnabled,
        allowAutoSubmit,
        autoLoginEnabled
    );

    return QStringLiteral(R"JS((function(cfg) {
  'use strict';
  const STATE_KEY = '__ez4SsoState';
  if (!window[STATE_KEY]) {
    window[STATE_KEY] = {
      bridge: null,
      lastUsername: '',
      lastPassword: '',
      pendingOutcome: null,
      listenersInstalled: false,
      observer: null,
      retryTimer: null,
      postSubmitObserver: null,
      submittedOnPage: false
    };
  }
  const state = window[STATE_KEY];

  function disconnectTimers() {
    if (state.observer) {
      state.observer.disconnect();
      state.observer = null;
    }
    if (state.retryTimer) {
      clearInterval(state.retryTimer);
      state.retryTimer = null;
    }
  }

  function flushBridge() {
    if (!state.bridge) return;
    if (state.lastUsername && state.lastPassword && typeof state.bridge.onCredentialsObserved === 'function') {
      state.bridge.onCredentialsObserved(state.lastUsername, state.lastPassword);
    }
    if (state.pendingOutcome && typeof state.bridge.onAutoLoginOutcome === 'function') {
      const pending = state.pendingOutcome;
      state.pendingOutcome = null;
      state.bridge.onAutoLoginOutcome(pending.status, pending.reason);
    }
  }

  function notifyCredentials(u, p) {
    if (!u || !p) return;
    state.lastUsername = u;
    state.lastPassword = p;
    if (state.bridge && typeof state.bridge.onCredentialsObserved === 'function') {
      state.bridge.onCredentialsObserved(u, p);
    }
  }

  function notifyOutcome(status, reason) {
    const r = reason || '';
    if (state.bridge && typeof state.bridge.onAutoLoginOutcome === 'function') {
      state.bridge.onAutoLoginOutcome(status, r);
    } else {
      state.pendingOutcome = { status: status, reason: r };
    }
  }

  function isElementVisible(el) {
    if (!el || el.nodeType !== 1) return false;
    let cur = el;
    while (cur && cur.nodeType === 1) {
      if (cur.hasAttribute('hidden') || cur.getAttribute('aria-hidden') === 'true') {
        return false;
      }
      const style = window.getComputedStyle(cur);
      if (!style || style.display === 'none' || style.visibility === 'hidden' || parseFloat(style.opacity || '1') <= 0) {
        return false;
      }
      cur = cur.parentElement;
    }
    if ((el.getAttribute('type') || '').trim().toLowerCase() === 'hidden') {
      return false;
    }
    const rect = el.getBoundingClientRect();
    if (window.innerWidth > 0 && window.innerHeight > 0) {
      return rect.width > 0 && rect.height > 0;
    }
    return true;
  }

  function isSkippedNonUsernameInput(el) {
    const type = (el.getAttribute('type') || 'text').trim().toLowerCase();
    const allowed = (type === '' || type === 'text' || type === 'email' || type === 'tel');
    if (!allowed) return true;
    if ((el.getAttribute('role') || '').toLowerCase() === 'searchbox') return true;
    if ((el.getAttribute('autocomplete') || '').toLowerCase() === 'one-time-code') return true;
    const meta = [
      el.id || '',
      el.name || '',
      typeof el.className === 'string' ? el.className : '',
      el.placeholder || '',
      el.getAttribute('aria-label') || ''
    ].join(' ');
    return /captcha|verify|vcode|authcode|checkcode|imgcode|smscode|seccode|search|验证码|校验码|图形码|动态码|搜索/i.test(meta);
  }

  function findCredentialInputs() {
    const allInputs = Array.from(document.querySelectorAll('input'));
    const visibleInputs = allInputs.filter(function(el) {
      return !el.disabled && !el.readOnly && isElementVisible(el);
    });
    const passwordInput = visibleInputs.find(function(el) {
      return (el.getAttribute('type') || '').trim().toLowerCase() === 'password';
    });
    if (!passwordInput) return null;

    const pwIndex = visibleInputs.indexOf(passwordInput);
    const sameForm = passwordInput.form;

    function findNearestBefore(preferSameForm) {
      for (let i = pwIndex - 1; i >= 0; --i) {
        const candidate = visibleInputs[i];
        if (preferSameForm && sameForm && candidate.form !== sameForm) continue;
        if (!isSkippedNonUsernameInput(candidate)) {
          return candidate;
        }
      }
      return null;
    }

    const usernameInput = (sameForm ? findNearestBefore(true) : null) || findNearestBefore(false);
    return { usernameInput: usernameInput, passwordInput: passwordInput };
  }

  function captureFromDom() {
    const found = findCredentialInputs();
    if (!found || !found.usernameInput || !found.passwordInput) return;
    const u = (found.usernameInput.value || '').trim();
    const p = found.passwordInput.value || '';
    if (u && p) {
      notifyCredentials(u, p);
    }
  }

  function installCaptureListeners() {
    if (state.listenersInstalled) return;
    state.listenersInstalled = true;
    document.addEventListener('input', captureFromDom, true);
    document.addEventListener('change', captureFromDom, true);
    document.addEventListener('submit', captureFromDom, true);
    document.addEventListener('click', function(ev) {
      const target = ev.target && ev.target.closest ? ev.target.closest('button, input[type="submit"], input[type="button"], [role="button"], a') : null;
      if (target) captureFromDom();
    }, true);
    document.addEventListener('keydown', function(ev) {
      if (ev.key === 'Enter') captureFromDom();
    }, true);
  }

  const CAPTCHA_ATTR_RE = /captcha|verify|vcode|验证码|滑块/i;
  const CAPTCHA_TEXT_RE = /captcha|vcode|验证码|滑块/i;
  const ERROR_TEXT_RE = /错误|失败|incorrect|invalid|锁定|locked/i;

  function detectCaptchaOrError() {
    const captchaCandidates = document.querySelectorAll(
      'input, img, canvas, iframe, [id*="captcha" i], [class*="captcha" i], [id*="vcode" i], [class*="vcode" i], [id*="verify" i], [class*="verify" i], [class*="slider" i], [id*="slider" i]'
    );
    for (let i = 0; i < captchaCandidates.length; ++i) {
      const el = captchaCandidates[i];
      const tag = el.tagName ? el.tagName.toLowerCase() : '';
      if (tag === 'html' || tag === 'body' || tag === 'form') continue;
      if (!isElementVisible(el)) continue;
      const meta = [
        el.id || '',
        el.name || '',
        typeof el.className === 'string' ? el.className : '',
        el.getAttribute('placeholder') || '',
        el.getAttribute('alt') || '',
        el.getAttribute('src') || '',
        el.getAttribute('aria-label') || ''
      ].join(' ');
      if (CAPTCHA_ATTR_RE.test(meta)) {
        return 'captcha';
      }
      if (tag !== 'input' && tag !== 'img' && tag !== 'canvas' && tag !== 'iframe') {
        const txt = (el.innerText || el.textContent || '').trim();
        if (txt.length > 0 && txt.length <= 120 && CAPTCHA_ATTR_RE.test(txt)) {
          return 'captcha';
        }
      }
    }

    const textElements = document.querySelectorAll('div, span, p, label, li, strong, em, b, small, [role="alert"]');
    for (let i = 0; i < textElements.length; ++i) {
      const el = textElements[i];
      if (!isElementVisible(el)) continue;
      if (el.children.length > 3) continue;
      const txt = (el.innerText || el.textContent || '').trim();
      if (txt.length > 0 && txt.length <= 200) {
        if (ERROR_TEXT_RE.test(txt)) {
          return 'error';
        }
        if (CAPTCHA_TEXT_RE.test(txt)) {
          return 'captcha';
        }
      }
    }
    return '';
  }

  function setNativeInputValue(input, value) {
    if (!input) return;
    input.focus();
    const descriptor = Object.getOwnPropertyDescriptor(window.HTMLInputElement.prototype, 'value');
    if (descriptor && typeof descriptor.set === 'function') {
      descriptor.set.call(input, value);
    } else {
      input.value = value;
    }
    input.dispatchEvent(new Event('input', { bubbles: true, cancelable: true }));
    input.dispatchEvent(new Event('change', { bubbles: true, cancelable: true }));
  }

  function findSubmitElement(passwordInput) {
    const scopes = passwordInput.form ? [passwordInput.form, document] : [document];
    const loginTextRe = /登录|登\s*录|sign\s*in|log\s*in|submit/i;
    for (let sc = 0; sc < scopes.length; ++sc) {
      const scope = scopes[sc];
      const buttons = Array.from(scope.querySelectorAll('button, input[type="submit"], [role="button"], a')).filter(function(el) {
        return !el.disabled && isElementVisible(el);
      });
      for (let i = 0; i < buttons.length; ++i) {
        const el = buttons[i];
        const meta = [
          el.innerText || el.textContent || '',
          el.value || '',
          el.id || '',
          typeof el.className === 'string' ? el.className : ''
        ].join(' ');
        if (loginTextRe.test(meta)) {
          return el;
        }
      }
      const typedSubmit = buttons.find(function(el) {
        const tag = el.tagName ? el.tagName.toLowerCase() : '';
        const t = (el.getAttribute('type') || '').toLowerCase();
        return (tag === 'input' && t === 'submit')
          || (tag === 'button' && (t === 'submit' || (t !== 'button' && t !== 'reset')));
      });
      if (typedSubmit) return typedSubmit;
    }
    return null;
  }

  function watchPostSubmitErrors() {
    if (state.postSubmitObserver || !document.documentElement) return;
    state.postSubmitObserver = new MutationObserver(function() {
      const blocker = detectCaptchaOrError();
      if (blocker) {
        state.postSubmitObserver.disconnect();
        state.postSubmitObserver = null;
        notifyOutcome('blocked', blocker);
      }
    });
    state.postSubmitObserver.observe(document.documentElement, {
      childList: true,
      subtree: true,
      attributes: true,
      characterData: true
    });
    setTimeout(function() {
      if (state.postSubmitObserver) {
        state.postSubmitObserver.disconnect();
        state.postSubmitObserver = null;
      }
    }, 4000);
  }

  function attemptStep() {
    const blocker = detectCaptchaOrError();
    if (blocker) {
      disconnectTimers();
      notifyOutcome('blocked', blocker);
      return true;
    }

    const found = findCredentialInputs();
    if (!found) {
      return false;
    }

    if (!cfg.autoLoginEnabled) {
      disconnectTimers();
      notifyOutcome('manual_required', 'auto_login_disabled');
      return true;
    }

    if (!cfg.autoFill || !cfg.allowAutoSubmit || state.submittedOnPage) {
      disconnectTimers();
      notifyOutcome('blocked', 'auto_submit_not_allowed');
      return true;
    }

    if (!found.usernameInput || !cfg.username || !cfg.password) {
      disconnectTimers();
      notifyOutcome('manual_required', 'missing_username_input_or_credentials');
      return true;
    }

    disconnectTimers();
    setNativeInputValue(found.usernameInput, cfg.username);
    setNativeInputValue(found.passwordInput, cfg.password);
    notifyCredentials(cfg.username, cfg.password);

    const postFillBlocker = detectCaptchaOrError();
    if (postFillBlocker) {
      notifyOutcome('blocked', postFillBlocker);
      return true;
    }

    state.submittedOnPage = true;
    notifyOutcome('submitted', 'auto_submit');
    watchPostSubmitErrors();

    const submitEl = findSubmitElement(found.passwordInput);
    if (submitEl) {
      submitEl.click();
    } else if (found.passwordInput.form) {
      if (typeof found.passwordInput.form.requestSubmit === 'function') {
        found.passwordInput.form.requestSubmit();
      } else {
        found.passwordInput.form.submit();
      }
    } else {
      notifyOutcome('blocked', 'no_submit_button');
    }
    return true;
  }

  function startWorkflow() {
    installCaptureListeners();
    if (attemptStep()) return;

    const deadline = Date.now() + 2000;
    if (document.documentElement) {
      state.observer = new MutationObserver(function() {
        attemptStep();
      });
      state.observer.observe(document.documentElement, {
        childList: true,
        subtree: true,
        attributes: true
      });
    }
    state.retryTimer = setInterval(function() {
      if (attemptStep()) return;
      if (Date.now() >= deadline) {
        disconnectTimers();
        notifyOutcome('not_found', 'timeout');
      }
    }, 150);
  }

  if (!state.bridge
      && window.webkit
      && window.webkit.messageHandlers
      && window.webkit.messageHandlers.ssoBridge
      && typeof window.webkit.messageHandlers.ssoBridge.postMessage === 'function') {
    const nativeBridge = window.webkit.messageHandlers.ssoBridge;
    state.bridge = {
      onCredentialsObserved: function(u, p) {
        nativeBridge.postMessage({ type: 'credentials', username: u, password: p });
      },
      onAutoLoginOutcome: function(status, reason) {
        nativeBridge.postMessage({ type: 'outcome', status: status, reason: reason });
      }
    };
    flushBridge();
  } else if (!state.bridge
      && window.chrome
      && window.chrome.webview
      && typeof window.chrome.webview.postMessage === 'function') {
    const nativeBridge = window.chrome.webview;
    state.bridge = {
      onCredentialsObserved: function(u, p) {
        nativeBridge.postMessage({ type: 'credentials', username: u, password: p });
      },
      onAutoLoginOutcome: function(status, reason) {
        nativeBridge.postMessage({ type: 'outcome', status: status, reason: reason });
      }
    };
    flushBridge();
  } else if (typeof QWebChannel !== 'undefined' && typeof qt !== 'undefined' && qt.webChannelTransport && !state.bridge) {
    new QWebChannel(qt.webChannelTransport, function(channel) {
      state.bridge = channel.objects.ssoBridge;
      flushBridge();
    });
  }
  startWorkflow();
})(%1);)JS").arg(encodedConfig);
}

bool SsoLoginWebView::isCallbackUrl(const QUrl &url) const
{
    if (!callbackServerUrl.isValid() || callbackServerUrl.host().isEmpty())
    {
        return false;
    }
    const auto effectivePort = [](const QUrl &value)
    {
        const int defaultPort =
            value.scheme().compare("https", Qt::CaseInsensitive) == 0 ? 443 : 80;
        return value.port(defaultPort);
    };
    return url.scheme().compare(
               callbackServerUrl.scheme(),
               Qt::CaseInsensitive
           ) == 0
        && url.host().compare(
               callbackServerUrl.host(),
               Qt::CaseInsensitive
           ) == 0
        && effectivePort(url) == effectivePort(callbackServerUrl);
}

QUrl SsoLoginWebView::currentUrl() const
{
#if defined(Q_OS_MACOS)
    return macCurrentUrl();
#elif defined(Q_OS_WIN)
    return winCurrentUrl();
#else
    return webEngineView != nullptr ? webEngineView->url() : QUrl();
#endif
}

void SsoLoginWebView::reject()
{
    if (silentFallbackTimer != nullptr)
    {
        silentFallbackTimer->stop();
    }
    if (!loginCompletedEmitted)
    {
        loginCompletedEmitted = true;
        emit loginCompleted(QString());
    }

    QDialog::reject();
    if (testAttribute(Qt::WA_DeleteOnClose))
    {
        deleteLater();
    }
}

void SsoLoginWebView::closeEvent(QCloseEvent *event)
{
    if (silentFallbackTimer != nullptr)
    {
        silentFallbackTimer->stop();
    }
    if (!loginCompletedEmitted)
    {
        loginCompletedEmitted = true;
        emit loginCompleted(QString());
    }

    QDialog::closeEvent(event);
}
