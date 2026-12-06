#ifndef SSOLOGINWEBVIEW_H
#define SSOLOGINWEBVIEW_H

#include <QCloseEvent>
#include <QDialog>
#include <QString>
#include <QUrl>

class QTimer;
class QWebChannel;
class QWebEnginePage;
class QWebEngineProfile;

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
    QWebEngineProfile *profile() const;
    QWebEnginePage *page() const;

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
    void setupProfilePage(const QString &profileId);
    void setupConnections();
    void onPageLoadFinished(bool ok);
    void onCredentialsObserved(const QString &username, const QString &password);
    void onAutoLoginOutcome(const QString &status, const QString &reason);
    void completeWithCallbackUrl(const QUrl &url);
    void revealDialog();
    bool isCallbackUrl(const QUrl &url) const;

    Ui::SsoLoginWebView *ui;
    QWebEngineProfile *webEngineProfile = nullptr;
    QWebEnginePage *webEnginePage = nullptr;
    QWebChannel *webChannel = nullptr;
    SsoWebBridge *webBridge = nullptr;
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
