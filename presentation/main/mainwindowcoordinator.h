#ifndef MAINWINDOWCOORDINATOR_H
#define MAINWINDOWCOORDINATOR_H

#include <QObject>
#include <QString>

#include <optional>

class AuthDialogCoordinator;
class ConnectionManager;
class ProfileService;
class SystemProxySession;
class UpdateChecker;
class QWidget;

class MainWindowCoordinator : public QObject
{
    Q_OBJECT

public:
    MainWindowCoordinator(
        QWidget *parentWidget,
        const QString &overrideConfigPath,
        QObject *parent = nullptr
    );

    ProfileService *profiles() const;
    ConnectionManager *connections() const;
    SystemProxySession *systemProxy() const;
    UpdateChecker *updates() const;
    AuthDialogCoordinator *authenticationDialogs() const;

    std::optional<QString> systemProxyOwnerProfileId() const;
    void setSystemProxyOwnerProfileId(const std::optional<QString> &profileId);

    void prepareForShutdown();

signals:
    void systemProxyOwnerChanged(const std::optional<QString> &ownerProfileId);

private:
    ProfileService *profileService;
    ConnectionManager *connectionManager;
    SystemProxySession *systemProxySession;
    UpdateChecker *updateChecker;
    AuthDialogCoordinator *authenticationCoordinator;
    std::optional<QString> proxyOwnerProfileId;
};

#endif // MAINWINDOWCOORDINATOR_H
