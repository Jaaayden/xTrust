#include <QCoreApplication>
#include <QDebug>
#include <QSettings>
#include <QTemporaryDir>

#include "application/applicationconstants.h"
#include "application/settingsmigrator.h"

namespace
{
bool migratesKnownVersions()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath("profile.ini"), QSettings::IniFormat);
    settings.setValue("Common/ConfigVersion", 4);

    const auto action = SettingsMigrator::prepare(settings);
    const bool passed =
        action == SettingsMigrationAction::None
        && settings.value("VPN/Protocol").toString() == "easyconnect";
    if (!passed)
    {
        qCritical() << "migratesKnownVersions failed";
    }
    return passed;
}

bool recommendsResetForUnsupportedVersions()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath("profile.ini"), QSettings::IniFormat);
    settings.setValue("Common/ConfigVersion", 5);
    const bool passed =
        SettingsMigrator::prepare(settings) ==
        SettingsMigrationAction::RecommendReset;
    if (!passed)
    {
        qCritical() << "recommendsResetForUnsupportedVersions failed";
    }
    return passed;
}

bool migratesV8ZjuConnectGroupLosslessly()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath("v8_profile.ini"), QSettings::IniFormat);
    settings.setValue("Common/ConfigVersion", 8);
    settings.setValue("Credential/Username", "alice");
    settings.setValue("ZJUConnect/Protocol", "atrust");
    settings.setValue("ZJUConnect/ServerAddress", "vpn.example.com");
    settings.setValue("ZJUConnect/SOCKS5Port", 11082);
    settings.setValue("ZJUConnect/DisableZJUDNS", true);
    settings.setValue("ZJUConnect/ZJUDefault", true);
    settings.sync();

    const auto action = SettingsMigrator::prepare(settings);
    SettingsMigrator::finish(settings, false);

    const bool hasLegacyKey = [&settings]()
    {
        for (const QString &key : settings.allKeys())
        {
            if (key.startsWith("ZJUConnect/"))
            {
                return true;
            }
        }
        return false;
    }();

    const bool passed =
        action == SettingsMigrationAction::None
        && !hasLegacyKey
        && !settings.contains("VPN/ZJUDefault")
        && !settings.contains("VPN/DisableZJUDNS")
        && settings.value("Credential/Username").toString() == "alice"
        && settings.value("VPN/Protocol").toString() == "atrust"
        && settings.value("VPN/ServerAddress").toString() == "vpn.example.com"
        && settings.value("VPN/SOCKS5Port").toInt() == 11082
        && settings.value("VPN/DisableRemoteDNS").toBool()
        && settings.value("Common/ConfigVersion").toInt() == ApplicationConstants::ConfigVersion;
    if (!passed)
    {
        qCritical() << "migratesV8ZjuConnectGroupLosslessly failed";
    }
    return passed;
}

bool importsLegacyAndMixedIniFiles()
{
    QTemporaryDir directory;
    QSettings source(directory.filePath("import_source.ini"), QSettings::IniFormat);
    source.setValue("Common/ConfigVersion", 8);
    source.setValue("ZJUConnect/ServerAddress", "legacy.example.com");
    source.setValue("ZJUConnect/SOCKS5Port", 11080);
    source.setValue("ZJUConnect/DisableZJUDNS", true);
    source.setValue("ZJUConnect/ZJUDefault", true);
    source.setValue("VPN/SOCKS5Port", 11090);
    source.sync();

    QSettings target(directory.filePath("target.ini"), QSettings::IniFormat);
    target.setValue("VPN/ServerAddress", "old-target.example.com");
    target.setValue("VPN/SOCKS5Port", 11084);
    target.sync();

    SettingsMigrator::importFrom(source, target);

    const bool passed =
        !target.contains("ZJUConnect/ServerAddress")
        && !target.contains("VPN/ZJUDefault")
        && !target.contains("VPN/DisableZJUDNS")
        && target.value("VPN/ServerAddress").toString() == "legacy.example.com"
        && target.value("VPN/SOCKS5Port").toInt() == 11090
        && target.value("VPN/DisableRemoteDNS").toBool()
        && target.value("Common/ConfigVersion").toInt() == ApplicationConstants::ConfigVersion;
    if (!passed)
    {
        qCritical() << "importsLegacyAndMixedIniFiles failed";
    }
    return passed;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    return migratesKnownVersions()
        && recommendsResetForUnsupportedVersions()
        && migratesV8ZjuConnectGroupLosslessly()
        && importsLegacyAndMixedIniFiles() ? 0 : 1;
}
