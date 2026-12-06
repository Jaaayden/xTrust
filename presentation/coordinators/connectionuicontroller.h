#ifndef CONNECTIONUICONTROLLER_H
#define CONNECTIONUICONTROLLER_H

#include <QObject>
#include <QString>
#include <QSystemTrayIcon>

#include <functional>
#include <optional>

#include "core/connectionerror.h"

class ApplicationLogger;
class AuthDialogCoordinator;
class ConnectionManager;
class ProfileService;
class SystemProxySession;
class QWidget;

class ConnectionUiController : public QObject
{
    Q_OBJECT

public:
    using ProxyOwnerGetter = std::function<std::optional<QString>()>;
    using ProxyOwnerSetter = std::function<void(const std::optional<QString> &)>;
    using NotificationHandler = std::function<void(
        const QString &title,
        const QString &content,
        QSystemTrayIcon::MessageIcon icon
    )>;

    ConnectionUiController(
        QWidget *parentWidget,
        ProfileService *profileService,
        ConnectionManager *connectionManager,
        SystemProxySession *systemProxySession,
        AuthDialogCoordinator *authenticationDialogs,
        ApplicationLogger *applicationLogger,
        ProxyOwnerGetter proxyOwnerGetter,
        ProxyOwnerSetter proxyOwnerSetter,
        NotificationHandler notificationHandler,
        QObject *parent = nullptr
    );

    void connectProfile(const QString &profileId);
    void disconnectProfile(const QString &profileId);
    void toggleProfile(const QString &profileId);
    void disconnectAll();
    void toggleSystemProxy(const QString &profileId);
    void connectAutoStartProfiles(
        bool forceConnectSelected,
        const QString &selectedProfileId
    );

private:
    void startConnection(
        const QString &profileId,
        const QString &username,
        const QString &password,
        const QString &phone = QString()
    );
    void enableSystemProxyFor(
        const QString &profileId,
        bool skipExternalConflictPrompt = false
    );
    void showConnectionError(const QString &displayName, ZJU_ERROR error);
    QString displayName(const QString &profileId) const;

    QWidget *parentWidget;
    ProfileService *profileService;
    ConnectionManager *connectionManager;
    SystemProxySession *systemProxySession;
    AuthDialogCoordinator *authenticationDialogs;
    ApplicationLogger *applicationLogger;
    ProxyOwnerGetter proxyOwnerGetter;
    ProxyOwnerSetter proxyOwnerSetter;
    NotificationHandler notificationHandler;
};

#endif // CONNECTIONUICONTROLLER_H
