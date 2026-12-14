#ifndef CONNECTIONMANAGER_H
#define CONNECTIONMANAGER_H

#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

#include "application/connectionsession.h"
#include "core/connectionconflict.h"
#include "core/connectionprofile.h"

class ConnectionManager : public QObject
{
    Q_OBJECT

public:
    using CoreProcessFactory = std::function<CoreProcess *()>;

    struct StartResult
    {
        bool started = false;
        ConnectionConflict conflict;
        QString errorMessage;
    };

    explicit ConnectionManager(
        CoreProcessFactory coreProcessFactory,
        QObject *parent = nullptr
    );

    StartResult startSession(
        const QString &profileId,
        const QString &displayName,
        const ConnectionProfile &profile,
        const ReconnectPolicy &reconnectPolicy
    );
    void stopSession(const QString &profileId);
    void stopAll();

    void submitInput(const QString &profileId, const QByteArray &data);
    void cancelInteractiveInput(const QString &profileId);
    void submitSudoPassword(
        const QString &profileId,
        const QString &password,
        bool remember
    );

    ConnectionState state(const QString &profileId) const;
    bool isActive(const QString &profileId) const;
    bool hasAnyActiveSession() const;
    QStringList activeProfileIds() const;
    QString activeTunProfileId() const;
    bool renameInactiveSession(const QString &oldId, const QString &newId);
    void removeInactiveSession(const QString &profileId);

signals:
    void stateChanged(const QString &profileId, ConnectionState state);
    void tunnelHealthChanged(const QString &profileId, bool healthy, const QString &reason);
    void outputRead(const QString &profileId, const QString &output);
    void graphCaptcha(const QString &profileId, const QString &graphFile);
    void smsCode(const QString &profileId, bool showSkipSecondaryAuthOption);
    void totpCode(const QString &profileId);
    void randCode(const QString &profileId);
    void radiusCode(const QString &profileId, bool showSkipSecondaryAuthOption);
    void ssoAuth(const QString &profileId);
    void askSudoPass(const QString &profileId);
    void savedSudoPasswordRejected(const QString &profileId);
    void reconnectScheduled(const QString &profileId, int delayMs);
    void finished(const QString &profileId, CoreError error);

private:
    struct ManagedSession
    {
        QString profileId;
        QString displayName;
        ConnectionProfile profile;
        ConnectionSession *session = nullptr;
    };

    ConnectionSession *ensureSession(
        const QString &profileId,
        const QString &displayName
    );
    void connectSessionSignals(ManagedSession &entry);
    QString formatConflictMessage(const ConnectionConflict &conflict) const;

    CoreProcessFactory coreProcessFactory;
    QMap<QString, ManagedSession> sessions;
};

#endif // CONNECTIONMANAGER_H
