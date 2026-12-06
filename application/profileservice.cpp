#include "profileservice.h"

#include <QFileInfo>
#include <QSet>
#include <QSettings>

#include <utility>

#include "application/profilebackend.h"
#include "core/connectionconflict.h"

ProfileService::ProfileService(
    std::unique_ptr<ProfileBackend> backend,
    const QString &overrideConfigPath,
    QObject *parent
)
    : QObject(parent),
      profileBackend(std::move(backend)),
      currentSettings(nullptr),
      overrideConfiguration(!overrideConfigPath.isEmpty())
{
    if (!overrideConfiguration)
    {
        currentId = profileBackend->activeProfile();
        currentSettings = settingsFor(currentId);
    }
    else
    {
        currentId = "custom";
        overrideSettings = new QSettings(overrideConfigPath, QSettings::IniFormat);
        currentSettings = overrideSettings;
    }
}

ProfileService::~ProfileService()
{
    if (overrideSettings != nullptr)
    {
        overrideSettings->sync();
        delete overrideSettings;
        overrideSettings = nullptr;
    }

    for (auto it = settingsCache.begin(); it != settingsCache.end(); ++it)
    {
        if (it.value() != nullptr)
        {
            it.value()->sync();
            delete it.value();
        }
    }
    settingsCache.clear();
    currentSettings = nullptr;
}

QSettings *ProfileService::settings() const
{
    return currentSettings;
}

QSettings *ProfileService::settingsFor(const QString &profileId)
{
    if (overrideConfiguration && profileId == currentId && overrideSettings != nullptr)
    {
        return overrideSettings;
    }

    auto cached = settingsCache.find(profileId);
    if (cached != settingsCache.end())
    {
        return cached.value();
    }

    const QString path = profileBackend->profilePath(profileId);
    if (!profileId.isEmpty() && !QFileInfo::exists(path))
    {
        return nullptr;
    }

    auto *loaded = new QSettings(path, QSettings::IniFormat);
    settingsCache.insert(profileId, loaded);
    return loaded;
}

QString ProfileService::currentProfileId() const
{
    return currentId;
}

QStringList ProfileService::profiles() const
{
    return profileBackend->listProfiles();
}

QStringList ProfileService::allProfileIds() const
{
    if (overrideConfiguration)
    {
        return {currentId};
    }

    QStringList ids{QString()};
    ids.append(profileBackend->listProfiles());
    return ids;
}

QString ProfileService::displayName(const QString &profileId) const
{
    if (overrideConfiguration && profileId == currentId)
    {
        return QStringLiteral("自定义配置");
    }
    return profileId.isEmpty() ? QStringLiteral("默认") : profileId;
}

bool ProfileService::usesOverrideConfiguration() const
{
    return overrideConfiguration;
}

bool ProfileService::switchTo(const QString &profileId)
{
    if (!overrideConfiguration && profileId == currentId)
    {
        return true;
    }

    if (!QFileInfo::exists(profileBackend->profilePath(profileId)))
    {
        return false;
    }

    if (currentSettings != nullptr)
    {
        currentSettings->sync();
    }
    if (!profileBackend->setActiveProfile(profileId))
    {
        return false;
    }

    overrideConfiguration = false;
    currentId = profileId;
    currentSettings = settingsFor(profileId);
    return true;
}

QString ProfileService::createProfileFrom(
    const QString &requestedName,
    const QString &sourceProfileId
)
{
    QSettings *sourceSettings = settingsFor(sourceProfileId);
    if (sourceSettings == nullptr)
    {
        sourceSettings = currentSettings;
    }
    if (sourceSettings != nullptr)
    {
        sourceSettings->sync();
    }

    const QString sourcePath = sourceSettings != nullptr
        ? sourceSettings->fileName()
        : QString();
    const QString newProfileId = profileBackend->createProfile(
        requestedName,
        sourcePath
    );
    if (newProfileId.isEmpty())
    {
        return {};
    }

    QSet<int> usedPorts;
    const QStringList existingIds = overrideConfiguration
        ? (QStringList{currentId} + profileBackend->listProfiles())
        : (QStringList{QString()} + profileBackend->listProfiles());
    for (const QString &id : existingIds)
    {
        if (id == newProfileId)
        {
            continue;
        }
        QSettings *profileSettings = settingsFor(id);
        if (profileSettings == nullptr)
        {
            continue;
        }
        const int socks = profileSettings->value("ZJUConnect/SOCKS5Port").toInt();
        const int http = profileSettings->value("ZJUConnect/HTTPPort").toInt();
        const int dnsPort = extractBindPort(
            profileSettings->value("ZJUConnect/DNSServerBind").toString()
        );
        const int ssPort = extractShadowsocksPort(
            profileSettings->value("ZJUConnect/ShadowsocksURL").toString()
        );
        if (socks > 0)
        {
            usedPorts.insert(socks);
        }
        if (http > 0)
        {
            usedPorts.insert(http);
        }
        if (dnsPort > 0)
        {
            usedPorts.insert(dnsPort);
        }
        if (ssPort > 0)
        {
            usedPorts.insert(ssPort);
        }
    }

    const ProxyPortPair basePair{
        sourceSettings != nullptr
            ? sourceSettings->value("ZJUConnect/SOCKS5Port", 11080).toInt()
            : 11080,
        sourceSettings != nullptr
            ? sourceSettings->value("ZJUConnect/HTTPPort", 11081).toInt()
            : 11081
    };
    const ProxyPortPair nextPorts = allocateNextProxyPorts(basePair, usedPorts);

    QSettings *createdSettings = settingsFor(newProfileId);
    if (createdSettings != nullptr)
    {
        createdSettings->setValue("ZJUConnect/SOCKS5Port", nextPorts.socksPort);
        createdSettings->setValue("ZJUConnect/HTTPPort", nextPorts.httpPort);
        createdSettings->setValue("Common/ConnectAfterStart", false);
        createdSettings->setValue("Common/AutoSetProxy", false);
        createdSettings->sync();
    }

    emit profilesChanged();
    return newProfileId;
}

QString ProfileService::createAndSwitch(const QString &requestedName)
{
    const QString profileId = createProfileFrom(requestedName, currentId);
    if (profileId.isEmpty() || !switchTo(profileId))
    {
        if (!profileId.isEmpty())
        {
            releaseCachedSettings(profileId);
            profileBackend->removeProfile(profileId);
            emit profilesChanged();
        }
        return {};
    }
    return profileId;
}

bool ProfileService::renameProfile(const QString &oldId, const QString &newProfileId)
{
    if (oldId.isEmpty() || (overrideConfiguration && oldId == currentId))
    {
        return false;
    }

    const QString normalizedNewId = profileBackend->normalizeProfileId(newProfileId);
    if (normalizedNewId.isEmpty() || oldId == normalizedNewId)
    {
        return false;
    }

    const bool renamingCurrent = !overrideConfiguration && oldId == currentId;
    if (QSettings *oldSettings = settingsCache.value(oldId, nullptr))
    {
        oldSettings->sync();
    }

    if (!profileBackend->renameProfile(oldId, normalizedNewId))
    {
        return false;
    }

    if (renamingCurrent)
    {
        if (!profileBackend->setActiveProfile(normalizedNewId))
        {
            profileBackend->renameProfile(normalizedNewId, oldId);
            return false;
        }
        releaseCachedSettings(oldId);
        currentId = normalizedNewId;
        currentSettings = settingsFor(currentId);
    }
    else
    {
        releaseCachedSettings(oldId);
    }

    emit profilesChanged();
    return true;
}

bool ProfileService::renameCurrent(const QString &newProfileId)
{
    return renameProfile(currentId, newProfileId);
}

bool ProfileService::removeProfile(const QString &profileId)
{
    if (profileId.isEmpty() || (overrideConfiguration && profileId == currentId))
    {
        return false;
    }

    const bool removingCurrent = !overrideConfiguration && profileId == currentId;
    const QString defaultProfilePath = profileBackend->profilePath("");
    if (removingCurrent && !QFileInfo::exists(defaultProfilePath))
    {
        return false;
    }

    if (QSettings *targetSettings = settingsCache.value(profileId, nullptr))
    {
        targetSettings->sync();
    }

    if (removingCurrent && !profileBackend->setActiveProfile(""))
    {
        return false;
    }

    releaseCachedSettings(profileId);
    if (!profileBackend->removeProfile(profileId))
    {
        if (removingCurrent)
        {
            profileBackend->setActiveProfile(profileId);
            currentSettings = settingsFor(profileId);
        }
        return false;
    }

    if (removingCurrent)
    {
        currentId.clear();
        currentSettings = settingsFor(QString());
    }

    emit profilesChanged();
    return true;
}

bool ProfileService::removeCurrentAndSwitchToDefault()
{
    return removeProfile(currentId);
}

QString ProfileService::normalizeProfileId(const QString &name) const
{
    return profileBackend->normalizeProfileId(name);
}

bool ProfileService::silentStartEnabled() const
{
    return profileBackend->silentStartEnabled();
}

void ProfileService::migrateAutoStartSetting(bool enabled)
{
    profileBackend->setAutoStartEnabled(enabled);
}

void ProfileService::releaseCachedSettings(const QString &profileId)
{
    auto it = settingsCache.find(profileId);
    if (it != settingsCache.end())
    {
        if (it.value() != nullptr)
        {
            it.value()->sync();
            if (currentSettings == it.value())
            {
                currentSettings = nullptr;
            }
            delete it.value();
        }
        settingsCache.erase(it);
    }
}
