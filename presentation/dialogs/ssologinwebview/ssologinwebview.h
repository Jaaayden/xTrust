#ifndef SSOLOGINWEBVIEW_H
#define SSOLOGINWEBVIEW_H

#include <QCloseEvent>
#include <QDialog>
#include <QString>
#include <QUrl>
#include <QVariant>

class QTimer;

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
class QWebChannel;
class QWebEnginePage;
class QWebEngineProfile;
class QWebEngineView;
#endif

namespace Ui
{
class SsoLoginWebView;
}

class SsoWebBridge : public QObject
{
    Q_OBJECT

public:
    explicit SsoWebBridge(QObject *parent = nullptr);

    Q_INVOKABLE void onCredentialsObserved(const QString &username, const QString &password);
    Q_INVOKABLE void onAutoLoginOutcome(const QString &status, const QString &reason);

signals:
    void credentialsObserved(const QString &username, const QString &password);
    void autoLoginOutcome(const QString &status, const QString &reason);
};

class SsoLoginWebView : public QDialog
{
    Q_OBJECT

public:
    explicit SsoLoginWebView(
        QWidget *parent = nullptr,
        const QString &profileId = {}
    );
    ~SsoLoginWebView() override;

    void setInitialUrl(const QUrl &url);
    void setCallbackServerUrl(const QUrl &url);
    void setAutoLoginConfig(
        const QString &username,
        const QString &password,
        bool autoLoginEnabled,
        bool silentAutoLogin
    );
    void startLogin();

    void setRememberCredentialsChecked(bool checked);
    bool isRememberCredentialsChecked() const;

    bool isAutoLoginEnabled() const;
    bool isSilentAutoLoginEnabled() const;
    QString autoLoginUsername() const;
    bool hasAutoSubmittedOnce() const;
    bool isSilentFallbackTimerActive() const;
    void setSilentFallbackTimeoutMs(int timeoutMs);

    QUrl currentUrl() const;
    bool hasPersistentCookieStorage() const;
    bool loadHtmlForTesting(
        const QString &html,
        const QUrl &baseUrl = QUrl(QStringLiteral("https://ids.example.com/login")),
        int timeoutMs = 5000
    );
    QVariant runJavaScriptForTesting(const QString &script, int timeoutMs = 3000);

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
    QWebEngineProfile *profile() const;
    QWebEnginePage *page() const;
#endif

    static QString safeStorageKey(const QString &profileId);

    static QString buildAutoLoginScript(
        const QString &username,
        const QString &password,
        bool autoFillEnabled,
        bool allowAutoSubmit,
        bool autoLoginEnabled
    );

public slots:
    void reject() override;

signals:
    void loginCompleted(const QString &url);
    void credentialsCaptured(const QString &username, const QString &password);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
#if defined(Q_OS_MACOS)
    friend struct MacWebViewPrivate;
    void setupMacWebView(const QString &profileId);
    void destroyMacWebView();
    void loadMacUrl(const QUrl &url);
    void evaluateMacJavaScript(const QString &script);
    void macGoBack();
    void macGoForward();
    void macReload();
    QUrl macCurrentUrl() const;
    bool macHasPersistentCookieStorage() const;
    bool macLoadHtmlForTesting(const QString &html, const QUrl &baseUrl, int timeoutMs);
    QVariant macRunJavaScriptForTesting(const QString &script, int timeoutMs);
#elif defined(Q_OS_WIN)
    friend struct WinWebViewPrivate;
    void setupWinWebView(const QString &profileId);
    void destroyWinWebView();
    void loadWinUrl(const QUrl &url);
    void evaluateWinJavaScript(const QString &script);
    void winGoBack();
    void winGoForward();
    void winReload();
    QUrl winCurrentUrl() const;
    bool winHasPersistentCookieStorage() const;
    bool winLoadHtmlForTesting(const QString &html, const QUrl &baseUrl, int timeoutMs);
    QVariant winRunJavaScriptForTesting(const QString &script, int timeoutMs);
#else
    void setupProfilePage(const QString &profileId);
#endif
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    void handleNativeUrlChanged(const QUrl &url);
#endif
    void setupConnections();
    void onPageLoadFinished(bool ok);
    void onCredentialsObserved(const QString &username, const QString &password);
    void onAutoLoginOutcome(const QString &status, const QString &reason);
    void completeWithCallbackUrl(const QUrl &url);
    void revealDialog();
    bool isCallbackUrl(const QUrl &url) const;

    Ui::SsoLoginWebView *ui;
#if defined(Q_OS_MACOS)
    struct MacWebViewPrivate *macPrivate = nullptr;
#elif defined(Q_OS_WIN)
    struct WinWebViewPrivate *winPrivate = nullptr;
#else
    QWebEngineView *webEngineView = nullptr;
    QWebEngineProfile *webEngineProfile = nullptr;
    QWebEnginePage *webEnginePage = nullptr;
    QWebChannel *webChannel = nullptr;
    SsoWebBridge *webBridge = nullptr;
#endif
    QTimer *silentFallbackTimer = nullptr;

    QUrl callbackServerUrl;
    QString savedUsername;
    QString savedPassword;
    QString capturedUsername;
    QString capturedPassword;
    bool autoLoginEnabled = false;
    bool silentAutoLogin = true;
    bool autoSubmittedOnce = false;
    bool autoSubmitBlocked = false;
    bool hasVisitedNonCallbackUrl = false;
    bool loginCompletedEmitted = false;
    int silentFallbackTimeoutMs = 5000;
};

#endif // SSOLOGINWEBVIEW_H
