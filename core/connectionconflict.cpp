#include "core/connectionconflict.h"

#include <QUrl>

namespace
{
int parseValidPort(const QString &text)
{
    bool ok = false;
    const int port = text.trimmed().toInt(&ok);
    return ok && port >= 1 && port <= 65535 ? port : 0;
}

bool isValidPortPair(int socksPort, int httpPort, const QSet<int> &usedPorts)
{
    return socksPort >= 1 && socksPort <= 65535
        && httpPort >= 1 && httpPort <= 65535
        && socksPort != httpPort
        && !usedPorts.contains(socksPort)
        && !usedPorts.contains(httpPort);
}
}

int extractBindPort(const QString &bindAddress)
{
    const QString trimmed = bindAddress.trimmed();
    if (trimmed.isEmpty())
    {
        return 0;
    }

    if (trimmed.startsWith('['))
    {
        const qsizetype closeBracket = trimmed.indexOf(']');
        if (closeBracket < 0 || closeBracket + 1 >= trimmed.size() || trimmed.at(closeBracket + 1) != ':')
        {
            return 0;
        }
        return parseValidPort(trimmed.mid(closeBracket + 2));
    }

    const qsizetype colonCount = trimmed.count(':');
    if (colonCount == 1)
    {
        const qsizetype colonIndex = trimmed.indexOf(':');
        return parseValidPort(trimmed.mid(colonIndex + 1));
    }
    if (colonCount == 0)
    {
        return parseValidPort(trimmed);
    }

    return 0;
}

int extractShadowsocksPort(const QString &shadowsocksUrl)
{
    const QString trimmed = shadowsocksUrl.trimmed();
    if (trimmed.isEmpty())
    {
        return 0;
    }

    const QUrl url(trimmed);
    if (url.isValid() && url.port() >= 1 && url.port() <= 65535)
    {
        return url.port();
    }

    return extractBindPort(trimmed);
}

QList<LocalPortBinding> extractLocalListeningPorts(const ConnectionProfile &profile)
{
    QList<LocalPortBinding> bindings;

    const auto appendIfValid = [&bindings](int port, const QString &service)
    {
        if (port > 0)
        {
            bindings.append({port, service});
        }
    };

    appendIfValid(extractBindPort(profile.proxy.socksBind), QStringLiteral("SOCKS5 代理"));
    appendIfValid(extractBindPort(profile.proxy.httpBind), QStringLiteral("HTTP 代理"));
    appendIfValid(extractBindPort(profile.dns.dnsServerBind), QStringLiteral("DNS 监听"));
    appendIfValid(extractShadowsocksPort(profile.proxy.shadowsocksUrl), QStringLiteral("Shadowsocks 代理"));

    return bindings;
}

ConnectionConflict checkConnectionConflict(
    const ActiveSessionDescriptor &candidate,
    const QList<ActiveSessionDescriptor> &activeSessions
)
{
    const QList<LocalPortBinding> candidatePorts = extractLocalListeningPorts(candidate.profile);

    for (qsizetype i = 0; i < candidatePorts.size(); ++i)
    {
        for (qsizetype j = i + 1; j < candidatePorts.size(); ++j)
        {
            if (candidatePorts.at(i).port == candidatePorts.at(j).port)
            {
                return {
                    ConflictKind::SelfPortConflict,
                    candidatePorts.at(i).port,
                    candidatePorts.at(i).service,
                    candidatePorts.at(j).service,
                    candidate.profileId,
                    candidate.displayName
                };
            }
        }
    }

    for (const ActiveSessionDescriptor &active : activeSessions)
    {
        if (active.profileId == candidate.profileId)
        {
            continue;
        }

        if (candidate.profile.tunnel.tunMode && active.profile.tunnel.tunMode)
        {
            return {
                ConflictKind::TunModeConflict,
                0,
                QStringLiteral("TUN 模式"),
                QStringLiteral("TUN 模式"),
                active.profileId,
                active.displayName
            };
        }

        const QList<LocalPortBinding> activePorts = extractLocalListeningPorts(active.profile);
        for (const LocalPortBinding &candidateBinding : candidatePorts)
        {
            for (const LocalPortBinding &activeBinding : activePorts)
            {
                if (candidateBinding.port == activeBinding.port)
                {
                    return {
                        ConflictKind::PortConflict,
                        candidateBinding.port,
                        candidateBinding.service,
                        activeBinding.service,
                        active.profileId,
                        active.displayName
                    };
                }
            }
        }
    }

    return {};
}

ProxyPortPair allocateNextProxyPorts(
    const ProxyPortPair &basePair,
    const QSet<int> &usedPorts
)
{
    const int initialSocks = (basePair.socksPort >= 1 && basePair.socksPort <= 65532)
        ? basePair.socksPort + 2
        : 11080;
    const int initialOffset = (basePair.httpPort > basePair.socksPort
                               && basePair.httpPort - basePair.socksPort <= 10)
        ? (basePair.httpPort - basePair.socksPort)
        : 1;
    const int initialHttp = initialSocks + initialOffset;

    for (int socks = initialSocks; socks + initialOffset <= 65535; socks += 2)
    {
        const int http = socks + initialOffset;
        if (isValidPortPair(socks, http, usedPorts))
        {
            return {socks, http};
        }
    }

    for (int socks = 11080; socks + 1 <= 65535; socks += 2)
    {
        if (isValidPortPair(socks, socks + 1, usedPorts))
        {
            return {socks, socks + 1};
        }
    }

    for (int socks = 1024; socks + 1 < 11080; socks += 2)
    {
        if (isValidPortPair(socks, socks + 1, usedPorts))
        {
            return {socks, socks + 1};
        }
    }

    return {initialSocks, initialHttp <= 65535 ? initialHttp : initialSocks + 1};
}
