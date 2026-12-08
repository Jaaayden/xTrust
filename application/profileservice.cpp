#include "profileservice.h"

#include <QFileInfo>
#include <QSet>
#include <QSettings>

#include <utility>

#include "application/defaultsettings.h"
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
        currentSettings = currentId.isEmpty() ? nullptr : settingsFor(currentId);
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

    if (profileId.isEmpty())
    {
        return nullptr;
    }

    auto cached = settingsCache.find(profileId);
    if (cached != settingsCache.end())
    {
        return cached.value();
    }

    const QString path = profileBackend->profilePath(profileId);
    if (path.isEmpty() || !QFileInfo::exists(path))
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

    return profileBackend->listProfiles();
}

QString ProfileService::displayName(const QString &profileId) const
{
    if (overrideConfiguration && profileId == currentId)
    {
        return QStringLiteral("自定义配置");
    }
    return profileId;
}

bool ProfileService::usesOverrideConfiguration() const
{
    return overrideConfiguration;
}

bool ProfileService::switchTo(const QString &profileId)
{
    if (profileId.isEmpty())
    {
        return false;
    }

    if (!overrideConfiguration && profileId == currentId && currentSettings != nullptr)
    {
        return true;
    }

    const QString path = profileBackend->profilePath(profileId);
    if (path.isEmpty() || !QFileInfo::exists(path))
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
    QSettings *sourceSettings = sourceProfileId.isEmpty()
        ? nullptr
        : settingsFor(sourceProfileId);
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
        : profileBackend->listProfiles();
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
        const int socks = profileSettings->value("VPN/SOCKS5Port").toInt();
        const int http = profileSettings->value("VPN/HTTPPort").toInt();
        const int dnsPort = extractBindPort(
            profileSettings->value("VPN/DNSServerBind").toString()
        );
        const int ssPort = extractShadowsocksPort(
            profileSettings->value("VPN/ShadowsocksURL").toString()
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

    const ProxyPortPair nextPorts = (sourceSettings == nullptr && usedPorts.isEmpty())
        ? ProxyPortPair{11080, 11081}
        : allocateNextProxyPorts(
            ProxyPortPair{
                sourceSettings != nullptr
                    ? sourceSettings->value("VPN/SOCKS5Port", 11080).toInt()
                    : 11080,
                sourceSettings != nullptr
                    ? sourceSettings->value("VPN/HTTPPort", 11081).toInt()
                    : 11081
            },
            usedPorts
        );

    QSettings *createdSettings = settingsFor(newProfileId);
    if (createdSettings != nullptr)
    {
        if (sourceSettings == nullptr && !createdSettings->contains("Common/ConfigVersion"))
        {
            DefaultSettings::reset(*createdSettings);
        }
        createdSettings->setValue("VPN/SOCKS5Port", nextPorts.socksPort);
        createdSettings->setValue("VPN/HTTPPort", nextPorts.httpPort);
        createdSettings->setValue("Common/ConnectAfterStart", false);
        createdSettings->setValue("Common/AutoSetProxy", false);
        createdSettings->sync();
    }

    emit profilesChanged();
    return newProfileId;
}

QString ProfileService::createBlankProfile(const QString &requestedName)
{
    if (overrideConfiguration)
    {
        return {};
    }

    const QString newProfileId = profileBackend->createProfile(requestedName, QString());
    if (newProfileId.isEmpty())
    {
        return {};
    }

    if (QSettings *createdSettings = settingsFor(newProfileId))
    {
        if (!createdSettings->contains("Common/ConfigVersion"))
        {
            DefaultSettings::reset(*createdSettings);
            createdSettings->sync();
        }
    }

    if (currentId.isEmpty())
    {
        if (profileBackend->setActiveProfile(newProfileId))
        {
            currentId = newProfileId;
            currentSettings = settingsFor(newProfileId);
        }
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
    QString fallbackId;
    if (removingCurrent)
    {
        for (const QString &candidateId : profileBackend->listProfiles())
        {
            if (candidateId != profileId)
            {
                fallbackId = candidateId;
                break;
            }
        }
    }

    if (QSettings *targetSettings = settingsCache.value(profileId, nullptr))
    {
        targetSettings->sync();
    }

    if (removingCurrent && !profileBackend->setActiveProfile(fallbackId))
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
        currentId = fallbackId;
        currentSettings = fallbackId.isEmpty() ? nullptr : settingsFor(fallbackId);
    }

    emit profilesChanged();
    return true;
}

bool ProfileService::removeCurrent()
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
