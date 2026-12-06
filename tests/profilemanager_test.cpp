#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>

#include "infrastructure/settings/profilemanager.h"

namespace
{
bool startsEmptyWhenFreshAndAllowsDeletingAll()
{
    QTemporaryDir directory;
    {
        ProfileManager manager(directory.path());
        if (!manager.listProfiles().isEmpty()
            || !manager.activeProfile().isEmpty()
            || QFileInfo::exists(QDir(directory.path()).filePath("config.ini")))
        {
            qCritical() << "fresh storage should start with zero profiles";
            return false;
        }

        const QString profileId = manager.createProfile("empty");
        if (profileId != "empty"
            || !QFileInfo::exists(manager.profilePath(profileId))
            || !manager.listProfiles().contains(profileId)
            || !manager.setActiveProfile(profileId))
        {
            qCritical() << "empty named profile file was not created";
            return false;
        }

        if (!manager.renameProfile("empty", "renamed")
            || manager.listProfiles() != QStringList{"renamed"}
            || !manager.setActiveProfile("renamed")
            || !manager.removeProfile("renamed")
            || !manager.setActiveProfile(QString()))
        {
            qCritical() << "profile rename or delete failed";
            return false;
        }
    }

    ProfileManager reopened(directory.path());
    if (!reopened.listProfiles().isEmpty() || !reopened.activeProfile().isEmpty())
    {
        qCritical() << "deleted profiles should not resurrect on reopen";
        return false;
    }
    return true;
}

bool migratesLegacyConfigIniToManageableDefaultProfile()
{
    QTemporaryDir directory;
    const QString legacyPath = QDir(directory.path()).filePath("config.ini");
    {
        QSettings legacySettings(legacyPath, QSettings::IniFormat);
        legacySettings.setValue("Credential/Username", "legacy-user");
        legacySettings.sync();
    }

    ProfileManager manager(directory.path());
    if (QFileInfo::exists(legacyPath)
        || manager.listProfiles() != QStringList{"default"}
        || manager.activeProfile() != "default"
        || !QFileInfo::exists(manager.profilePath("default")))
    {
        qCritical() << "legacy config.ini was not migrated to profiles/default.ini";
        return false;
    }

    QSettings migrated(manager.profilePath("default"), QSettings::IniFormat);
    if (migrated.value("Credential/Username").toString() != "legacy-user")
    {
        qCritical() << "migrated profile lost legacy settings";
        return false;
    }

    if (!manager.renameProfile("default", "work")
        || manager.listProfiles() != QStringList{"work"}
        || !manager.removeProfile("work")
        || !manager.listProfiles().isEmpty())
    {
        qCritical() << "migrated default profile could not be renamed or deleted";
        return false;
    }
    return true;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    return startsEmptyWhenFreshAndAllowsDeletingAll()
        && migratesLegacyConfigIniToManageableDefaultProfile() ? 0 : 1;
}
