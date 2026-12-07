#include "settingsprofileloader.h"

ConnectionProfile SettingsProfileLoader::load(
    const QSettings &settings,
    const QString &profileId,
    const QString &username,
    const QString &password
)
{
    ConnectionProfile profile;
    profile.profileId = profileId;
    const QString easyconnectAuthType = settings.value(
        "VPN/EasyConnectAuthType",
        settings.value("Credential/CertFile", "").toString().isEmpty()
            ? "password"
            : "certificate"
    ).toString();
    const bool useCertificate =
        settings.value("VPN/Protocol").toString() == "easyconnect"
        && easyconnectAuthType == "certificate";
    profile.credentials = {
        username,
        password,
        settings.value("Credential/TOTPSecret").toString(),
        useCertificate
            ? settings.value("Credential/CertFile", "").toString()
            : QString(),
        useCertificate
            ? QByteArray::fromBase64(
                  settings.value("Credential/CertPassword", "").toByteArray()
              )
            : QString(),
        settings.value("VPN/CredentialsAsArguments", false).toBool()
    };

    const QString countryCode = settings.value("VPN/PhoneCountryCode").toString();
    const QString phoneNumber = settings.value("VPN/PhoneNumber").toString();
    const QString phone = !countryCode.isEmpty() && !phoneNumber.isEmpty()
        ? countryCode + "-" + phoneNumber
        : QString();
    profile.endpoint = {
        settings.value("VPN/Protocol").toString(),
        settings.value("VPN/AuthType").toString(),
        settings.value("VPN/LoginDomain").toString(),
        phone,
        settings.value("VPN/ServerAddress").toString(),
        settings.value("VPN/ServerPort").toInt()
    };

    profile.dns = {
        settings.value("VPN/DNS").toString(),
        settings.value("VPN/DNSAuto").toBool(),
        settings.value("VPN/SecondaryDNS").toString(),
        settings.value("VPN/DNSTTL").toInt(),
        settings.value("VPN/DisableRemoteDNS").toBool(),
        settings.value("VPN/CustomDNS", "").toString(),
        settings.value("VPN/LocalDNSServer", "").toString(),
        settings.value("VPN/DNSServerBind", "").toString()
    };

    const QString bindPrefix = settings.value("VPN/OutsideAccess", false).toBool()
        ? "[::]:"
        : "127.0.0.1:";
    profile.proxy = {
        bindPrefix + QString::number(settings.value("VPN/SOCKS5Port").toInt()),
        bindPrefix + QString::number(settings.value("VPN/HTTPPort").toInt()),
        settings.value("VPN/ShadowsocksURL").toString(),
        settings.value("VPN/DialDirectProxy").toString(),
        settings.value("VPN/ProxyAll").toBool(),
        settings.value("VPN/CustomProxyDomain", "").toString()
    };

    profile.tunnel = {
        settings.value("VPN/TUNMode").toBool(),
        settings.value("VPN/AddRoute").toBool(),
        settings.value("VPN/DNSHijack").toBool(),
        settings.value("VPN/FakeIP").toBool(),
        settings.value("VPN/TCPTunnelMode").toBool(),
        settings.value("VPN/TCPPortForwarding").toString(),
        settings.value("VPN/UDPPortForwarding").toString()
    };

    profile.behavior = {
        settings.value("VPN/UpdateBestNodesInterval", 300).toInt(),
        !settings.value("VPN/MultiLine").toBool(),
        !settings.value("VPN/KeepAlive").toBool(),
        settings.value("VPN/KeepAliveURL", "").toString(),
        settings.value("VPN/BindInterface", "").toString(),
        settings.value("VPN/AutoDetectInterface", false).toBool(),
        settings.value("VPN/SkipDomainResource").toBool(),
        settings.value("VPN/DisableServerConfig").toBool()
    };

    profile.debug = {
        settings.value("VPN/Debug").toBool(),
        settings.value("VPN/DebugPCAP", false).toBool(),
        settings.value("VPN/DebugTLSLog", false).toBool()
    };

    profile.extraArguments = settings.value("VPN/ExtraArguments", "").toString();
    return profile;
}
