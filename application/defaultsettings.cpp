#include "application/defaultsettings.h"

#include <QSettings>

#include "application/applicationconstants.h"

void DefaultSettings::reset(QSettings &settings)
{
    settings.setValue("Credential/Username", "");
    settings.setValue("Credential/Password", "");
    settings.setValue("Credential/TOTPSecret", "");

    settings.setValue("Common/ConnectAfterStart", false);
    settings.setValue("Common/CheckUpdateAfterStart", false);
    settings.setValue("Common/AutoSetProxy", false);
    settings.setValue("Common/ReconnectTime", 1);
    settings.setValue("Common/AutoReconnect", false);
    settings.setValue("Common/SystemProxyBypass", "");

    settings.setValue("VPN/ServerAddress", "");
    settings.setValue("VPN/ServerPort", 443);
    settings.setValue("VPN/DNS", "");
    settings.setValue("VPN/DNSAuto", true);
    settings.setValue("VPN/SecondaryDNS", "");
    settings.setValue("VPN/LocalDNSServer", "");
    settings.setValue("VPN/DNSServerBind", "");
    settings.setValue("VPN/DNSTTL", 3600);
    settings.setValue("VPN/SOCKS5Port", 11080);
    settings.setValue("VPN/HTTPPort", 11081);
    settings.setValue("VPN/ShadowsocksURL", "");
    settings.setValue("VPN/DialDirectProxy", "");
    settings.setValue("VPN/UpdateBestNodesInterval", 300);
    settings.setValue("VPN/CredentialsAsArguments", false);

    settings.setValue("VPN/Protocol", "atrust");
    settings.setValue("VPN/EasyConnectAuthType", "password");
    settings.setValue("VPN/LoginDomain", "");
    settings.setValue("VPN/AuthType", "");
    settings.setValue("VPN/LoginURL", "");
    settings.setValue("VPN/SsoAutoLogin", false);
    settings.setValue("VPN/SsoSilentAutoLogin", true);
    settings.setValue("VPN/PhoneCountryCode", "86");
    settings.setValue("VPN/PhoneNumber", "");

    settings.setValue("VPN/MultiLine", false);
    settings.setValue("VPN/KeepAlive", false);
    settings.setValue("VPN/KeepAliveURL", "");
    settings.setValue("VPN/BindInterface", "");
    settings.setValue("VPN/OutsideAccess", false);
    settings.setValue("VPN/SkipDomainResource", false);
    settings.setValue("VPN/DisableServerConfig", false);
    settings.setValue("VPN/ProxyAll", false);
    settings.setValue("VPN/DisableRemoteDNS", false);
    settings.setValue("VPN/Debug", false);
    settings.setValue("VPN/DebugPCAP", false);
    settings.setValue("VPN/DebugTLSLog", false);

    settings.setValue("VPN/TUNMode", false);
    settings.setValue("VPN/AddRoute", false);
    settings.setValue("VPN/DNSHijack", false);
    settings.setValue("VPN/FakeIP", false);
    settings.setValue("VPN/TCPTunnelMode", false);
    settings.setValue("VPN/AutoDetectInterface", false);

    settings.setValue("VPN/TCPPortForwarding", "");
    settings.setValue("VPN/UDPPortForwarding", "");
    settings.setValue("VPN/CustomDNS", "");
    settings.setValue("VPN/CustomProxyDomain", "");
    settings.setValue("VPN/ExtraArguments", "");

    settings.setValue("Common/ConfigVersion", ApplicationConstants::ConfigVersion);
}
