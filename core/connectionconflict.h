#ifndef CONNECTIONCONFLICT_H
#define CONNECTIONCONFLICT_H

#include <QList>
#include <QSet>
#include <QString>

#include "core/connectionprofile.h"

struct LocalPortBinding
{
    int port = 0;
    QString service;
};

struct ActiveSessionDescriptor
{
    QString profileId;
    QString displayName;
    ConnectionProfile profile;
};

enum class ConflictKind
{
    None,
    SelfPortConflict,
    PortConflict,
    TunModeConflict,
};

struct ConnectionConflict
{
    ConflictKind kind = ConflictKind::None;
    int port = 0;
    QString service;
    QString otherService;
    QString conflictingProfileId;
    QString conflictingDisplayName;

    bool hasConflict() const
    {
        return kind != ConflictKind::None;
    }
};

struct ProxyPortPair
{
    int socksPort = 11080;
    int httpPort = 11081;
};

int extractBindPort(const QString &bindAddress);
int extractShadowsocksPort(const QString &shadowsocksUrl);
QList<LocalPortBinding> extractLocalListeningPorts(const ConnectionProfile &profile);

ConnectionConflict checkConnectionConflict(
    const ActiveSessionDescriptor &candidate,
    const QList<ActiveSessionDescriptor> &activeSessions
);

ProxyPortPair allocateNextProxyPorts(
    const ProxyPortPair &basePair,
    const QSet<int> &usedPorts
);

#endif // CONNECTIONCONFLICT_H
