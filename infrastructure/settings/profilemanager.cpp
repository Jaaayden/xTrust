#include "profilemanager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

namespace
{
bool createEmptyFile(const QString &path)
{
    const QFileInfo fileInfo(path);
    if (fileInfo.exists())
    {
        return fileInfo.isFile();
    }

    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly);
}

bool copyIfPresent(const QString &sourcePath, const QString &targetPath)
{
    const QFileInfo sourceInfo(sourcePath);
    if (!sourceInfo.exists() || !sourceInfo.isFile() || QFileInfo::exists(targetPath))
    {
        return false;
    }
    return QFile::copy(sourcePath, targetPath);
}
}

ProfileManager::ProfileManager(const QString &storageRoot, const QString &legacyAppRoot)
{
    configRootPath = storageRoot.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
        : storageRoot;
    profilesPath = QDir(configRootPath).filePath("profiles");
    statePath = QDir(configRootPath).filePath("state.ini");
    legacyDefaultProfilePath = QDir(configRootPath).filePath("config.ini");

    ensureStorage();

    QString effectiveLegacyRoot = legacyAppRoot;
    if (storageRoot.isEmpty() && effectiveLegacyRoot.isEmpty())
    {
        const QString cleanRoot = QDir::cleanPath(configRootPath);
        effectiveLegacyRoot = QFileInfo(cleanRoot).dir().filePath(QStringLiteral("EZ4Connect"));
    }
    if (!effectiveLegacyRoot.isEmpty())
    {
        migrateLegacyAppConfig(effectiveLegacyRoot);
    }

    migrateLegacyDefaultProfile();
}

QStringList ProfileManager::listProfiles() const
{
    QDir profilesDir(profilesPath);
    QStringList profiles;
    for (const QFileInfo &entry : profilesDir.entryInfoList(QStringList() << "*.ini", QDir::Files, QDir::Name))
    {
        if (entry.fileName() == "state.ini")
        {
            continue;
        }
        profiles << entry.baseName();
    }
    return profiles;
}

QString ProfileManager::activeProfile() const
{
    QSettings state(statePath, QSettings::IniFormat);
    QString profileId = normalizeProfileId(state.value("Profile/Active").toString());

    if (!profileId.isEmpty() && QFileInfo::exists(profilePath(profileId)))
    {
        return profileId;
    }

    const QStringList existingProfiles = listProfiles();
    profileId = existingProfiles.isEmpty() ? QString() : existingProfiles.first();
    if (state.value("Profile/Active").toString() != profileId)
    {
        state.setValue("Profile/Active", profileId);
        state.sync();
    }
    return profileId;
}

bool ProfileManager::setActiveProfile(const QString &profileId) const
{
    const QString normalizedId = normalizeProfileId(profileId);
    if (!normalizedId.isEmpty() && !QFileInfo::exists(profilePath(normalizedId)))
    {
        return false;
    }

    QSettings state(statePath, QSettings::IniFormat);
    state.setValue("Profile/Active", normalizedId);
    state.sync();
    return state.status() == QSettings::NoError;
}

QString ProfileManager::profilePath(const QString &profileId) const
{
    const QString normalizedId = normalizeProfileId(profileId);
    if (normalizedId.isEmpty())
    {
        return QString();
    }
    return QDir(profilesPath).filePath(normalizedId + ".ini");
}

QString ProfileManager::createProfile(const QString &requestedName, const QString &sourcePath) const
{
    const QString normalizedId = ensureUniqueProfileId(normalizeProfileId(requestedName));
    const QString path = profilePath(normalizedId);

    if (!sourcePath.isEmpty() && QFileInfo::exists(sourcePath))
    {
        if (QFile::exists(path))
        {
            QFile::remove(path);
        }
        if (!QFile::copy(sourcePath, path))
        {
            return QString();
        }
    }
    else
    {
        if (!createEmptyFile(path))
        {
            return {};
        }
    }

    return normalizedId;
}

bool ProfileManager::renameProfile(const QString &oldId, const QString &newId) const
{
    const QString sourceId = normalizeProfileId(oldId);
    const QString targetId = normalizeProfileId(newId);
    if (sourceId.isEmpty() || targetId.isEmpty() || sourceId == targetId)
    {
        return false;
    }

    const QString sourcePath = profilePath(sourceId);
    const QString targetPath = profilePath(targetId);
    if (!QFileInfo::exists(sourcePath) || QFileInfo::exists(targetPath))
    {
        return false;
    }

    return QFile::rename(sourcePath, targetPath);
}

bool ProfileManager::removeProfile(const QString &profileId) const
{
    const QString normalizedId = normalizeProfileId(profileId);
    if (normalizedId.isEmpty())
    {
        return false;
    }
    return QFile::remove(profilePath(normalizedId));
}

QString ProfileManager::normalizeProfileId(const QString &name) const
{
    QString normalized = name.trimmed();
    normalized.replace(QRegularExpression("[^a-zA-Z0-9_-]"), "_");
    normalized.replace(QRegularExpression("_+"), "_");
    if (normalized.startsWith('_'))
    {
        normalized.remove(0, 1);
    }
    if (normalized.endsWith('_'))
    {
        normalized.chop(1);
    }
    return normalized;
}

bool ProfileManager::autoStartEnabled() const
{
    QSettings state(statePath, QSettings::IniFormat);
    return state.value("Global/AutoStart", false).toBool();
}

void ProfileManager::setAutoStartEnabled(bool enabled) const
{
    QSettings state(statePath, QSettings::IniFormat);
    state.setValue("Global/AutoStart", enabled);
    state.sync();
}

bool ProfileManager::silentStartEnabled() const
{
    QSettings state(statePath, QSettings::IniFormat);
    return state.value("Global/SilentStart", false).toBool();
}

void ProfileManager::setSilentStartEnabled(bool enabled) const
{
    QSettings state(statePath, QSettings::IniFormat);
    state.setValue("Global/SilentStart", enabled);
    state.sync();
}

bool ProfileManager::showTrayIconEnabled() const
{
    QSettings state(statePath, QSettings::IniFormat);
    return state.value("Global/ShowTrayIcon", true).toBool();
}

void ProfileManager::setShowTrayIconEnabled(bool enabled) const
{
    QSettings state(statePath, QSettings::IniFormat);
    state.setValue("Global/ShowTrayIcon", enabled);
    state.sync();
}

bool ProfileManager::showDockIconEnabled() const
{
    QSettings state(statePath, QSettings::IniFormat);
    return state.value("Global/ShowDockIcon", true).toBool();
}

void ProfileManager::setShowDockIconEnabled(bool enabled) const
{
    QSettings state(statePath, QSettings::IniFormat);
    state.setValue("Global/ShowDockIcon", enabled);
    state.sync();
}

bool ProfileManager::checkUpdateAfterStartEnabled() const
{
    QSettings state(statePath, QSettings::IniFormat);
    if (state.contains("Global/CheckUpdateAfterStart"))
    {
        return state.value("Global/CheckUpdateAfterStart", true).toBool();
    }

    const QString activeId = activeProfile();
    const QString path = activeId.isEmpty() ? QString() : profilePath(activeId);
    if (!path.isEmpty() && QFileInfo::exists(path))
    {
        const QSettings profileSettings(path, QSettings::IniFormat);
        if (profileSettings.contains("Common/CheckUpdateAfterStart"))
        {
            return profileSettings.value("Common/CheckUpdateAfterStart", true).toBool();
        }
    }
    return true;
}

void ProfileManager::setCheckUpdateAfterStartEnabled(bool enabled) const
{
    QSettings state(statePath, QSettings::IniFormat);
    state.setValue("Global/CheckUpdateAfterStart", enabled);
    state.sync();
}

bool ProfileManager::suppressProxyOverrideWarningEnabled() const
{
    QSettings state(statePath, QSettings::IniFormat);
    if (state.contains("Global/SuppressProxyOverrideWarning"))
    {
        return state.value("Global/SuppressProxyOverrideWarning", false).toBool();
    }

    for (const QString &id : listProfiles())
    {
        const QString path = profilePath(id);
        if (!path.isEmpty() && QFileInfo::exists(path))
        {
            const QSettings profileSettings(path, QSettings::IniFormat);
            if (profileSettings.value("Common/SuppressProxyOverrideWarning", false).toBool())
            {
                return true;
            }
        }
    }
    return false;
}

void ProfileManager::setSuppressProxyOverrideWarningEnabled(bool enabled) const
{
    QSettings state(statePath, QSettings::IniFormat);
    state.setValue("Global/SuppressProxyOverrideWarning", enabled);
    state.sync();
}

void ProfileManager::migrateLegacyAppConfig(const QString &legacyRootPath) const
{
    if (legacyRootPath.isEmpty())
    {
        return;
    }

    const QFileInfo legacyInfo(legacyRootPath);
    if (!legacyInfo.exists() || !legacyInfo.isDir())
    {
        return;
    }

    const QString currentCanonical = QDir(configRootPath).canonicalPath();
    const QString legacyCanonical = QDir(legacyRootPath).canonicalPath();
    if (!currentCanonical.isEmpty() && currentCanonical == legacyCanonical)
    {
        return;
    }

    const bool hasExistingProfiles = !QDir(profilesPath)
        .entryInfoList(QStringList() << QStringLiteral("*.ini"), QDir::Files)
        .isEmpty();
    if (hasExistingProfiles
        || QFileInfo::exists(statePath)
        || QFileInfo::exists(legacyDefaultProfilePath))
    {
        return;
    }

    ensureStorage();

    const QDir legacyRootDir(legacyRootPath);
    const QDir legacyProfilesDir(legacyRootDir.filePath(QStringLiteral("profiles")));
    if (legacyProfilesDir.exists())
    {
        const QFileInfoList entries = legacyProfilesDir.entryInfoList(
            QStringList() << QStringLiteral("*.ini"),
            QDir::Files,
            QDir::Name
        );
        for (const QFileInfo &entry : entries)
        {
            const QString targetFile = QDir(profilesPath).filePath(entry.fileName());
            if (!QFileInfo::exists(targetFile))
            {
                QFile::copy(entry.absoluteFilePath(), targetFile);
            }
        }
    }

    copyIfPresent(legacyRootDir.filePath(QStringLiteral("state.ini")), statePath);
    copyIfPresent(legacyRootDir.filePath(QStringLiteral("config.ini")), legacyDefaultProfilePath);
}

QString ProfileManager::ensureUniqueProfileId(const QString &baseId) const
{
    QString candidate = baseId;
    if (candidate.isEmpty())
    {
        candidate = "profile";
    }

    if (!QFileInfo::exists(profilePath(candidate)))
    {
        return candidate;
    }

    int suffix = 2;
    while (QFileInfo::exists(profilePath(candidate + "_" + QString::number(suffix))))
    {
        suffix++;
    }
    return candidate + "_" + QString::number(suffix);
}

void ProfileManager::ensureStorage() const
{
    QDir configRoot(configRootPath);
    if (!configRoot.exists())
    {
        configRoot.mkpath(".");
    }

    QDir profilesDir(profilesPath);
    if (!profilesDir.exists())
    {
        profilesDir.mkpath(".");
    }
}

void ProfileManager::migrateLegacyDefaultProfile() const
{
    if (!QFileInfo::exists(legacyDefaultProfilePath))
    {
        return;
    }

    const QString migratedId = ensureUniqueProfileId(QStringLiteral("default"));
    const QString targetPath = profilePath(migratedId);
    bool moved = QFile::rename(legacyDefaultProfilePath, targetPath);
    if (!moved)
    {
        if (QFile::copy(legacyDefaultProfilePath, targetPath))
        {
            QFile::remove(legacyDefaultProfilePath);
            moved = true;
        }
    }

    if (moved)
    {
        QSettings state(statePath, QSettings::IniFormat);
        if (!state.contains("Profile/Active")
            || normalizeProfileId(state.value("Profile/Active").toString()).isEmpty())
        {
            state.setValue("Profile/Active", migratedId);
            state.sync();
        }
    }
}
