#include <QCoreApplication>
#include <QDebug>

#include "core/connectionconflict.h"

namespace
{
bool parsesBindAndShadowsocksPorts()
{
    const bool ok =
        extractBindPort("127.0.0.1:11080") == 11080
        && extractBindPort("[::]:11082") == 11082
        && extractBindPort(":1080") == 1080
        && extractBindPort("") == 0
        && extractBindPort("invalid") == 0
        && extractShadowsocksPort("ss://aes-128-gcm:pass@127.0.0.1:8388") == 8388
        && extractShadowsocksPort("ss://aes-128-gcm:pass@[::]:8390") == 8390
        && extractShadowsocksPort("") == 0;

    if (!ok)
    {
        qCritical() << "parsesBindAndShadowsocksPorts failed";
    }
    return ok;
}

bool detectsPortAndTunConflictsAcrossActiveSessions()
{
    ConnectionProfile first;
    first.profileId = "";
    first.proxy.socksBind = "127.0.0.1:11080";
    first.proxy.httpBind = "127.0.0.1:11081";

    ConnectionProfile second;
    second.profileId = "vpn2";
    second.proxy.socksBind = "127.0.0.1:11082";
    second.proxy.httpBind = "127.0.0.1:11083";

    const QList<ActiveSessionDescriptor> active{{"", "默认", first}};
    if (checkConnectionConflict({"vpn2", "vpn2", second}, active).hasConflict())
    {
        qCritical() << "disjoint ports should not conflict";
        return false;
    }

    ConnectionProfile httpOverlap = second;
    httpOverlap.proxy.httpBind = "127.0.0.1:11081";
    const ConnectionConflict httpConflict =
        checkConnectionConflict({"vpn2", "vpn2", httpOverlap}, active);
    if (httpConflict.kind != ConflictKind::PortConflict
        || httpConflict.port != 11081
        || httpConflict.conflictingProfileId != "")
    {
        qCritical() << "HTTP port overlap was not detected";
        return false;
    }

    ConnectionProfile dnsOverlap = second;
    dnsOverlap.dns.dnsServerBind = "127.0.0.1:11080";
    if (checkConnectionConflict({"vpn2", "vpn2", dnsOverlap}, active).kind
        != ConflictKind::PortConflict)
    {
        qCritical() << "DNS bind overlap with SOCKS5 port was not detected";
        return false;
    }

    ConnectionProfile ssOverlap = second;
    ssOverlap.proxy.shadowsocksUrl = "ss://aes-128-gcm:pw@127.0.0.1:11081";
    if (checkConnectionConflict({"vpn2", "vpn2", ssOverlap}, active).kind
        != ConflictKind::PortConflict)
    {
        qCritical() << "Shadowsocks overlap was not detected";
        return false;
    }

    ConnectionProfile tunFirst = first;
    tunFirst.tunnel.tunMode = true;
    ConnectionProfile tunSecond = second;
    tunSecond.tunnel.tunMode = true;
    const ConnectionConflict tunConflict = checkConnectionConflict(
        {"vpn2", "vpn2", tunSecond},
        {{"", "默认", tunFirst}}
    );
    if (tunConflict.kind != ConflictKind::TunModeConflict)
    {
        qCritical() << "TUN mode exclusivity conflict was not detected";
        return false;
    }

    ConnectionProfile selfOverlap = second;
    selfOverlap.proxy.httpBind = "127.0.0.1:11082";
    if (checkConnectionConflict({"vpn2", "vpn2", selfOverlap}, {}).kind
        != ConflictKind::SelfPortConflict)
    {
        qCritical() << "self port conflict was not detected";
        return false;
    }

    return true;
}

bool allocatesIncrementedNonCollidingPortPairs()
{
    const ProxyPortPair pair2 = allocateNextProxyPorts(
        {11080, 11081},
        {11080, 11081}
    );
    if (pair2.socksPort != 11082 || pair2.httpPort != 11083)
    {
        qCritical() << "expected 11082/11083, got" << pair2.socksPort << pair2.httpPort;
        return false;
    }

    const ProxyPortPair pair3 = allocateNextProxyPorts(
        {11080, 11081},
        {11080, 11081, 11082, 11083}
    );
    if (pair3.socksPort != 11084 || pair3.httpPort != 11085)
    {
        qCritical() << "expected 11084/11085, got" << pair3.socksPort << pair3.httpPort;
        return false;
    }

    const ProxyPortPair pairSkipPartial = allocateNextProxyPorts(
        {11080, 11081},
        {11080, 11081, 11083}
    );
    if (pairSkipPartial.socksPort != 11084 || pairSkipPartial.httpPort != 11085)
    {
        qCritical() << "expected skip to 11084/11085, got"
                    << pairSkipPartial.socksPort << pairSkipPartial.httpPort;
        return false;
    }

    return true;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    return parsesBindAndShadowsocksPorts()
        && detectsPortAndTunConflictsAcrossActiveSessions()
        && allocatesIncrementedNonCollidingPortPairs() ? 0 : 1;
}
