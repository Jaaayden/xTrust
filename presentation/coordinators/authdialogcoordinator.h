#ifndef AUTHDIALOGCOORDINATOR_H
#define AUTHDIALOGCOORDINATOR_H

#include <QList>
#include <QObject>
#include <QPointer>
#include <QSettings>

#include <functional>

class GraphCaptchaWindow;
class LoginWindow;
class QDialog;
class SsoLoginWebView;
class SudoWindow;
class QWidget;

class AuthDialogCoordinator : public QObject
{
    Q_OBJECT

public:
    using DisplayNameProvider = std::function<QString(const QString &profileId)>;
    using SessionActiveChecker = std::function<bool(const QString &profileId)>;
    using ProfileSettingsProvider = std::function<QSettings *(const QString &profileId)>;

    explicit AuthDialogCoordinator(
        QWidget *parentWidget,
        ProfileSettingsProvider settingsProvider = {},
        DisplayNameProvider displayNameProvider = {},
        SessionActiveChecker sessionActiveChecker = {},
        QObject *parent = nullptr
    );

    void setProfileSettingsProvider(ProfileSettingsProvider provider);
    void setDisplayNameProvider(DisplayNameProvider provider);
    void setSessionActiveChecker(SessionActiveChecker checker);

    void requestLogin(
        const QString &profileId,
        const QString &username,
        const QString &password
    );
    void requestPhoneNumber(
        const QString &profileId,
        const QString &countryCode,
        const QString &phoneNumber
    );
    void requestSudoPassword(const QString &profileId);
    void requestGraphCaptcha(const QString &profileId, const QString &graphFile);
    void requestSmsCode(const QString &profileId, bool showSkipSecondaryAuthOption);
    void requestTotpCode(const QString &profileId);
    void requestRadiusCode(const QString &profileId, bool showSkipSecondaryAuthOption);
    void requestSsoLogin(const QString &profileId);

    void cancelPendingForProfile(const QString &profileId);

signals:
    void loginSubmitted(
        const QString &profileId,
        const QString &username,
        const QString &password,
        bool saveDetails
    );
    void phoneNumberSubmitted(
        const QString &profileId,
        const QString &countryCode,
        const QString &phoneNumber,
        bool saveDetails
    );
    void sudoPasswordSubmitted(
        const QString &profileId,
        const QString &password,
        bool remember
    );
    void interactiveInputSubmitted(const QString &profileId, const QByteArray &input);
    void interactiveInputCancelled(const QString &profileId);

private:
    enum class RequestKind
    {
        Login,
        PhoneNumber,
        SudoPassword,
        GraphCaptcha,
        SmsCode,
        TotpCode,
        RadiusCode,
        SsoLogin,
    };

    struct AuthRequest
    {
        RequestKind kind;
        QString profileId;
        QString text1;
        QString text2;
        bool flag = false;
        bool requiresActiveSession = true;
    };

    void enqueueRequest(AuthRequest request);
    void processNextRequest();
    void finishActiveDialog();
    QSettings *settingsFor(const QString &profileId) const;
    QString displayNameFor(const QString &profileId) const;
    QString titled(const QString &profileId, const QString &title) const;

    void showLoginDialog(const AuthRequest &request);
    void showPhoneNumberDialog(const AuthRequest &request);
    void showSudoPasswordDialog(const AuthRequest &request);
    void showGraphCaptchaDialog(const AuthRequest &request);
    void showSmsCodeDialog(const AuthRequest &request);
    void showRadiusCodeDialog(const AuthRequest &request);
    void showTotpCodeDialog(const AuthRequest &request);
    void showSsoLoginDialog(const AuthRequest &request);

    QWidget *parentWidget;
    ProfileSettingsProvider settingsProvider;
    DisplayNameProvider displayNameProvider;
    SessionActiveChecker sessionActiveChecker;

    QList<AuthRequest> pendingRequests;
    bool activeDialog = false;
    QString activeProfileId;
    bool suppressCancelForActive = false;

    QPointer<QDialog> activeNonModalDialog;
    QPointer<LoginWindow> loginWindow;
    QPointer<QDialog> phoneNumberDialog;
    QPointer<SudoWindow> sudoWindow;
    QPointer<GraphCaptchaWindow> graphCaptchaWindow;
    QPointer<SsoLoginWebView> ssoLoginWebView;
};

#endif // AUTHDIALOGCOORDINATOR_H
