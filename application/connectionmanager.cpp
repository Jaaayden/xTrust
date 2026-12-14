#include "connectionmanager.h"

#include <utility>

ConnectionManager::ConnectionManager(
    CoreProcessFactory coreProcessFactory,
    QObject *parent
)
    : QObject(parent),
      coreProcessFactory(std::move(coreProcessFactory))
{
}

ConnectionManager::StartResult ConnectionManager::startSession(
    const QString &profileId,
    const QString &displayName,
    const ConnectionProfile &profile,
    const ReconnectPolicy &reconnectPolicy
)
{
    if (isActive(profileId))
    {
        return {
            false,
            {},
            QStringLiteral("配置「%1」正在运行或连接中。").arg(displayName)
        };
    }

    QList<ActiveSessionDescriptor> activeDescriptors;
    for (auto it = sessions.cbegin(); it != sessions.cend(); ++it)
    {
        if (it.value().session != nullptr && it.value().session->isActive())
        {
            activeDescriptors.append({
                it.value().profileId,
                it.value().displayName,
                it.value().profile
            });
        }
    }

    const ActiveSessionDescriptor candidate{profileId, displayName, profile};
    const ConnectionConflict conflict =
        checkConnectionConflict(candidate, activeDescriptors);
    if (conflict.hasConflict())
    {
        return {false, conflict, formatConflictMessage(conflict)};
    }

    ConnectionSession *session = ensureSession(profileId, displayName);
    if (session == nullptr)
    {
        return {false, {}, QStringLiteral("无法创建连接会话。")};
    }

    ManagedSession &entry = sessions[profileId];
    entry.displayName = displayName;
    entry.profile = profile;

    if (!session->start(profile, reconnectPolicy))
    {
        return {false, {}, QStringLiteral("无法启动该连接会话。")};
    }
    return {true, {}, {}};
}

void ConnectionManager::stopSession(const QString &profileId)
{
    auto it = sessions.find(profileId);
    if (it == sessions.end() || it.value().session == nullptr)
    {
        return;
    }
    it.value().session->stop();
}

void ConnectionManager::stopAll()
{
    for (auto it = sessions.begin(); it != sessions.end(); ++it)
    {
        if (it.value().session != nullptr && it.value().session->isActive())
        {
            it.value().session->stop();
        }
    }
}

void ConnectionManager::submitInput(const QString &profileId, const QByteArray &data)
{
    auto it = sessions.find(profileId);
    if (it != sessions.end() && it.value().session != nullptr)
    {
        it.value().session->submitInput(data);
    }
}

void ConnectionManager::cancelInteractiveInput(const QString &profileId)
{
    auto it = sessions.find(profileId);
    if (it != sessions.end() && it.value().session != nullptr)
    {
        it.value().session->cancelInteractiveInput();
    }
}

void ConnectionManager::submitSudoPassword(
    const QString &profileId,
    const QString &password,
    bool remember
)
{
    auto it = sessions.find(profileId);
    if (it != sessions.end() && it.value().session != nullptr)
    {
        it.value().session->submitSudoPassword(password, remember);
    }
}

ConnectionState ConnectionManager::state(const QString &profileId) const
{
    auto it = sessions.constFind(profileId);
    if (it == sessions.cend() || it.value().session == nullptr)
    {
        return ConnectionState::Disconnected;
    }
    return it.value().session->state();
}

bool ConnectionManager::isActive(const QString &profileId) const
{
    auto it = sessions.constFind(profileId);
    return it != sessions.cend()
        && it.value().session != nullptr
        && it.value().session->isActive();
}

bool ConnectionManager::hasAnyActiveSession() const
{
    for (auto it = sessions.cbegin(); it != sessions.cend(); ++it)
    {
        if (it.value().session != nullptr && it.value().session->isActive())
        {
            return true;
        }
    }
    return false;
}

QStringList ConnectionManager::activeProfileIds() const
{
    QStringList result;
    for (auto it = sessions.cbegin(); it != sessions.cend(); ++it)
    {
        if (it.value().session != nullptr && it.value().session->isActive())
        {
            result.append(it.key());
        }
    }
    return result;
}

QString ConnectionManager::activeTunProfileId() const
{
    for (auto it = sessions.cbegin(); it != sessions.cend(); ++it)
    {
        if (it.value().session != nullptr
            && it.value().session->isActive()
            && it.value().profile.tunnel.tunMode)
        {
            return it.key();
        }
    }
    return {};
}

bool ConnectionManager::renameInactiveSession(const QString &oldId, const QString &newId)
{
    if (oldId == newId || isActive(oldId) || isActive(newId))
    {
        return false;
    }

    auto it = sessions.find(oldId);
    if (it == sessions.end())
    {
        return true;
    }

    if (it.value().session != nullptr)
    {
        it.value().session->deleteLater();
    }
    sessions.erase(it);
    return true;
}

void ConnectionManager::removeInactiveSession(const QString &profileId)
{
    if (isActive(profileId))
    {
        return;
    }

    auto it = sessions.find(profileId);
    if (it != sessions.end())
    {
        if (it.value().session != nullptr)
        {
            it.value().session->deleteLater();
        }
        sessions.erase(it);
    }
}

ConnectionSession *ConnectionManager::ensureSession(
    const QString &profileId,
    const QString &displayName
)
{
    auto it = sessions.find(profileId);
    if (it != sessions.end() && it.value().session != nullptr)
    {
        return it.value().session;
    }

    if (!coreProcessFactory)
    {
        return nullptr;
    }
    CoreProcess *coreProcess = coreProcessFactory();
    if (coreProcess == nullptr)
    {
        return nullptr;
    }

    ManagedSession entry;
    entry.profileId = profileId;
    entry.displayName = displayName;
    entry.session = new ConnectionSession(coreProcess, this);
    connectSessionSignals(entry);
    sessions.insert(profileId, entry);
    return entry.session;
}

void ConnectionManager::connectSessionSignals(ManagedSession &entry)
{
    const QString profileId = entry.profileId;
    ConnectionSession *session = entry.session;

    connect(session, &ConnectionSession::stateChanged, this,
            [this, profileId](ConnectionState state)
            {
                emit stateChanged(profileId, state);
            });
    connect(session, &ConnectionSession::tunnelHealthChanged, this,
            [this, profileId](bool healthy, const QString &reason)
            {
                emit tunnelHealthChanged(profileId, healthy, reason);
            });
    connect(session, &ConnectionSession::outputRead, this,
            [this, profileId](const QString &output)
            {
                emit outputRead(profileId, output);
            });
    connect(session, &ConnectionSession::graphCaptcha, this,
            [this, profileId](const QString &graphFile)
            {
                emit graphCaptcha(profileId, graphFile);
            });
    connect(session, &ConnectionSession::smsCode, this,
            [this, profileId](bool showSkipSecondaryAuthOption)
            {
                emit smsCode(profileId, showSkipSecondaryAuthOption);
            });
    connect(session, &ConnectionSession::totpCode, this,
            [this, profileId]()
            {
                emit totpCode(profileId);
            });
    connect(session, &ConnectionSession::randCode, this,
            [this, profileId]()
            {
                emit randCode(profileId);
            });
    connect(session, &ConnectionSession::radiusCode, this,
            [this, profileId](bool showSkipSecondaryAuthOption)
            {
                emit radiusCode(profileId, showSkipSecondaryAuthOption);
            });
    connect(session, &ConnectionSession::ssoAuth, this,
            [this, profileId]()
            {
                emit ssoAuth(profileId);
            });
    connect(session, &ConnectionSession::askSudoPass, this,
            [this, profileId]()
            {
                emit askSudoPass(profileId);
            });
    connect(session, &ConnectionSession::savedSudoPasswordRejected, this,
            [this, profileId]()
            {
                emit savedSudoPasswordRejected(profileId);
            });
    connect(session, &ConnectionSession::reconnectScheduled, this,
            [this, profileId](int delayMs)
            {
                emit reconnectScheduled(profileId, delayMs);
            });
    connect(session, &ConnectionSession::finished, this,
            [this, profileId](CoreError error)
            {
                emit finished(profileId, error);
            });
}

QString ConnectionManager::formatConflictMessage(const ConnectionConflict &conflict) const
{
    switch (conflict.kind)
    {
    case ConflictKind::SelfPortConflict:
        return QStringLiteral(
            "当前配置的 %1 与 %2 使用了相同的本地端口 %3，请修改后再连接。"
        ).arg(conflict.service, conflict.otherService).arg(conflict.port);
    case ConflictKind::PortConflict:
        return QStringLiteral(
            "端口 %1（%2）已被正在运行的配置「%3」（%4）占用。\n\n"
            "请在设置中修改其中一个配置的本地端口后再同时连接。"
        ).arg(conflict.port).arg(conflict.service, conflict.conflictingDisplayName, conflict.otherService);
    case ConflictKind::TunModeConflict:
        return QStringLiteral(
            "配置「%1」当前已启用 TUN 模式，同时连接多个 VPN 时最多只能有一个配置启用 TUN 模式。\n\n"
            "若需通过 Surge 等代理软件同时分流多个 VPN，请关闭各配置的 TUN 模式，仅使用 SOCKS5 代理。"
        ).arg(conflict.conflictingDisplayName);
    case ConflictKind::None:
        return {};
    }
    return {};
}
