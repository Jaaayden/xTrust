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

bool migratesLegacyEZ4ConnectAppDirectoryNonDestructively()
{
    // Case 1: Multi-profile EZ4Connect directory with profiles/*.ini and state.ini
    {
        QTemporaryDir root;
        const QString legacyRoot = QDir(root.path()).filePath("EZ4Connect");
        const QString xtrustRoot = QDir(root.path()).filePath("xTrust");
        QDir().mkpath(QDir(legacyRoot).filePath("profiles"));

        {
            QSettings home(QDir(legacyRoot).filePath("profiles/home.ini"), QSettings::IniFormat);
            home.setValue("Credential/Username", "home-user");
            home.sync();

            QSettings lab(QDir(legacyRoot).filePath("profiles/lab.ini"), QSettings::IniFormat);
            lab.setValue("Credential/Username", "lab-user");
            lab.sync();

            QSettings state(QDir(legacyRoot).filePath("state.ini"), QSettings::IniFormat);
            state.setValue("Profile/Active", "lab");
            state.setValue("Global/SilentStart", true);
            state.setValue("Global/AutoStart", true);
            state.sync();
        }

        ProfileManager manager(xtrustRoot, legacyRoot);
        if (manager.listProfiles() != QStringList{"home", "lab"}
            || manager.activeProfile() != "lab"
            || !manager.silentStartEnabled()
            || !manager.autoStartEnabled())
        {
            qCritical() << "legacy multi-profile EZ4Connect directory was not migrated";
            return false;
        }

        QSettings migratedHome(manager.profilePath("home"), QSettings::IniFormat);
        QSettings migratedLab(manager.profilePath("lab"), QSettings::IniFormat);
        if (migratedHome.value("Credential/Username").toString() != "home-user"
            || migratedLab.value("Credential/Username").toString() != "lab-user")
        {
            qCritical() << "migrated profiles lost settings";
            return false;
        }

        // Legacy EZ4Connect files must remain intact
        if (!QFileInfo::exists(QDir(legacyRoot).filePath("profiles/home.ini"))
            || !QFileInfo::exists(QDir(legacyRoot).filePath("profiles/lab.ini"))
            || !QFileInfo::exists(QDir(legacyRoot).filePath("state.ini")))
        {
            qCritical() << "legacy EZ4Connect files were modified or removed";
            return false;
        }
    }

    // Case 2: Single-profile EZ4Connect directory with only config.ini
    {
        QTemporaryDir root;
        const QString legacyRoot = QDir(root.path()).filePath("EZ4Connect");
        const QString xtrustRoot = QDir(root.path()).filePath("xTrust");
        QDir().mkpath(legacyRoot);

        {
            QSettings legacyConfig(QDir(legacyRoot).filePath("config.ini"), QSettings::IniFormat);
            legacyConfig.setValue("Credential/Username", "single-user");
            legacyConfig.sync();
        }

        ProfileManager manager(xtrustRoot, legacyRoot);
        if (manager.listProfiles() != QStringList{"default"}
            || manager.activeProfile() != "default"
            || QFileInfo::exists(QDir(xtrustRoot).filePath("config.ini"))
            || !QFileInfo::exists(QDir(legacyRoot).filePath("config.ini")))
        {
            qCritical() << "legacy single-profile EZ4Connect config.ini migration failed";
            return false;
        }

        QSettings migratedDefault(manager.profilePath("default"), QSettings::IniFormat);
        if (migratedDefault.value("Credential/Username").toString() != "single-user")
        {
            qCritical() << "migrated default profile lost legacy config.ini settings";
            return false;
        }
    }

    return true;
}

bool doesNotOverwriteExistingXTrustConfigDuringLegacyMigration()
{
    // Subcase A: Existing xTrust profile & state.ini must not be overwritten
    {
        QTemporaryDir root;
        const QString legacyRoot = QDir(root.path()).filePath("EZ4Connect");
        const QString xtrustRoot = QDir(root.path()).filePath("xTrust");
        QDir().mkpath(QDir(legacyRoot).filePath("profiles"));
        QDir().mkpath(QDir(xtrustRoot).filePath("profiles"));

        {
            QSettings legacyExisting(QDir(legacyRoot).filePath("profiles/existing.ini"), QSettings::IniFormat);
            legacyExisting.setValue("Credential/Username", "old-user");
            legacyExisting.sync();

            QSettings legacyExtra(QDir(legacyRoot).filePath("profiles/extra.ini"), QSettings::IniFormat);
            legacyExtra.setValue("Credential/Username", "extra-user");
            legacyExtra.sync();

            QSettings legacyState(QDir(legacyRoot).filePath("state.ini"), QSettings::IniFormat);
            legacyState.setValue("Profile/Active", "extra");
            legacyState.sync();

            QSettings currentExisting(QDir(xtrustRoot).filePath("profiles/existing.ini"), QSettings::IniFormat);
            currentExisting.setValue("Credential/Username", "current-user");
            currentExisting.sync();

            QSettings currentState(QDir(xtrustRoot).filePath("state.ini"), QSettings::IniFormat);
            currentState.setValue("Profile/Active", "existing");
            currentState.sync();
        }

        ProfileManager manager(xtrustRoot, legacyRoot);
        if (manager.listProfiles() != QStringList{"existing"}
            || manager.activeProfile() != "existing")
        {
            qCritical() << "legacy migration overwrote existing xTrust profiles or state";
            return false;
        }

        QSettings currentExisting(manager.profilePath("existing"), QSettings::IniFormat);
        if (currentExisting.value("Credential/Username").toString() != "current-user")
        {
            qCritical() << "legacy migration overwrote existing xTrust profile contents";
            return false;
        }
    }

    // Subcase B: Existing state.ini alone (e.g., all profiles deleted) prevents re-import
    {
        QTemporaryDir root;
        const QString legacyRoot = QDir(root.path()).filePath("EZ4Connect");
        const QString xtrustRoot = QDir(root.path()).filePath("xTrust");
        QDir().mkpath(QDir(legacyRoot).filePath("profiles"));
        QDir().mkpath(QDir(xtrustRoot).filePath("profiles"));

        {
            QSettings legacyProfile(QDir(legacyRoot).filePath("profiles/home.ini"), QSettings::IniFormat);
            legacyProfile.setValue("Credential/Username", "home-user");
            legacyProfile.sync();

            QSettings currentState(QDir(xtrustRoot).filePath("state.ini"), QSettings::IniFormat);
            currentState.setValue("Profile/Active", "");
            currentState.sync();
        }

        ProfileManager manager(xtrustRoot, legacyRoot);
        if (!manager.listProfiles().isEmpty())
        {
            qCritical() << "legacy profiles should not import when state.ini already exists";
            return false;
        }
    }

    return true;
}

bool persistsTrayAndDockIconPreferencesWithTrueDefaults()
{
    QTemporaryDir root;
    const QString xtrustRoot = QDir(root.path()).filePath("xTrust");

    {
        ProfileManager manager(xtrustRoot);
        if (!manager.showTrayIconEnabled() || !manager.showDockIconEnabled())
        {
            qCritical() << "expected ShowTrayIcon and ShowDockIcon to default to true";
            return false;
        }
        manager.setShowTrayIconEnabled(false);
        manager.setShowDockIconEnabled(false);
    }

    {
        ProfileManager reloaded(xtrustRoot);
        if (reloaded.showTrayIconEnabled() || reloaded.showDockIconEnabled())
        {
            qCritical() << "expected updated ShowTrayIcon/ShowDockIcon preferences to persist";
            return false;
        }
        reloaded.setShowTrayIconEnabled(true);
        reloaded.setShowDockIconEnabled(true);
    }

    {
        ProfileManager reloaded(xtrustRoot);
        if (!reloaded.showTrayIconEnabled() || !reloaded.showDockIconEnabled())
        {
            qCritical() << "expected ShowTrayIcon/ShowDockIcon preferences to restore to true";
            return false;
        }
    }

    return true;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    return startsEmptyWhenFreshAndAllowsDeletingAll()
        && migratesLegacyConfigIniToManageableDefaultProfile()
        && migratesLegacyEZ4ConnectAppDirectoryNonDestructively()
        && doesNotOverwriteExistingXTrustConfigDuringLegacyMigration()
        && persistsTrayAndDockIconPreferencesWithTrueDefaults() ? 0 : 1;
}
