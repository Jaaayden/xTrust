#include "settingsmigrator.h"

#include <QSettings>
#include <QStringList>

#include "application/applicationconstants.h"
#include "application/defaultsettings.h"

namespace
{
QString mapLegacyVpnSubKey(const QString &subKey)
{
    if (subKey == QLatin1String("ZJUDefault"))
    {
        return {};
    }
    if (subKey == QLatin1String("DisableZJUDNS"))
    {
        return QStringLiteral("DisableRemoteDNS");
    }
    return subKey;
}
} // namespace

void SettingsMigrator::migrateLegacyVpnGroup(QSettings &settings)
{
    static constexpr QLatin1String LegacyPrefix("ZJUConnect/");
    static constexpr QLatin1String VpnPrefix("VPN/");

    const QStringList keys = settings.allKeys();
    bool hasLegacyKeys = false;
    for (const QString &key : keys)
    {
        if (!key.startsWith(LegacyPrefix))
        {
            continue;
        }
        hasLegacyKeys = true;
        const QString mappedSubKey = mapLegacyVpnSubKey(key.mid(LegacyPrefix.size()));
        if (mappedSubKey.isEmpty())
        {
            continue;
        }
        const QString targetKey = VpnPrefix + mappedSubKey;
        if (!settings.contains(targetKey))
        {
            settings.setValue(targetKey, settings.value(key));
        }
    }

    if (settings.contains(QStringLiteral("VPN/DisableZJUDNS")))
    {
        if (!settings.contains(QStringLiteral("VPN/DisableRemoteDNS")))
        {
            settings.setValue(
                QStringLiteral("VPN/DisableRemoteDNS"),
                settings.value(QStringLiteral("VPN/DisableZJUDNS"))
            );
        }
        settings.remove(QStringLiteral("VPN/DisableZJUDNS"));
    }
    if (settings.contains(QStringLiteral("VPN/ZJUDefault")))
    {
        settings.remove(QStringLiteral("VPN/ZJUDefault"));
    }

    if (hasLegacyKeys)
    {
        settings.remove(QStringLiteral("ZJUConnect"));
    }
}

void SettingsMigrator::importFrom(const QSettings &source, QSettings &target)
{
    static constexpr QLatin1String LegacyPrefix("ZJUConnect/");
    static constexpr QLatin1String VpnPrefix("VPN/");

    const QStringList keys = source.allKeys();
    for (const QString &key : keys)
    {
        if (!key.startsWith(LegacyPrefix))
        {
            continue;
        }
        const QString mappedSubKey = mapLegacyVpnSubKey(key.mid(LegacyPrefix.size()));
        if (!mappedSubKey.isEmpty())
        {
            target.setValue(VpnPrefix + mappedSubKey, source.value(key));
        }
    }

    for (const QString &key : keys)
    {
        if (key.startsWith(LegacyPrefix))
        {
            continue;
        }
        if (key == QLatin1String("VPN/ZJUDefault"))
        {
            continue;
        }
        if (key == QLatin1String("VPN/DisableZJUDNS"))
        {
            if (!source.contains(QStringLiteral("VPN/DisableRemoteDNS")))
            {
                target.setValue(QStringLiteral("VPN/DisableRemoteDNS"), source.value(key));
            }
            continue;
        }
        target.setValue(key, source.value(key));
    }

    target.remove(QStringLiteral("ZJUConnect"));
    target.remove(QStringLiteral("VPN/ZJUDefault"));
    target.remove(QStringLiteral("VPN/DisableZJUDNS"));
    target.setValue(
        QStringLiteral("Common/ConfigVersion"),
        ApplicationConstants::ConfigVersion
    );
    target.sync();
}

SettingsMigrationAction SettingsMigrator::prepare(QSettings &settings)
{
    const int configVersion = settings.value("Common/ConfigVersion", -1).toInt();
    if (configVersion == -1)
    {
        DefaultSettings::reset(settings);
        return SettingsMigrationAction::None;
    }

    migrateLegacyVpnGroup(settings);

    if (configVersion == 4)
    {
        settings.setValue("VPN/Protocol", "easyconnect");
        return SettingsMigrationAction::None;
    }
    if (configVersion == 6)
    {
        return SettingsMigrationAction::MigrateAutoStart;
    }
    if (configVersion == 8)
    {
        return SettingsMigrationAction::None;
    }
    if (configVersion < ApplicationConstants::ConfigVersion)
    {
        return SettingsMigrationAction::RecommendReset;
    }
    return SettingsMigrationAction::None;
}

void SettingsMigrator::finish(QSettings &settings, bool resetToDefaults)
{
    if (resetToDefaults)
    {
        settings.clear();
        DefaultSettings::reset(settings);
    }
    settings.setValue(
        "Common/ConfigVersion",
        ApplicationConstants::ConfigVersion
    );
    settings.sync();
}
