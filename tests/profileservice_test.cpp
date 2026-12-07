#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>

#include <memory>

#include "application/profilebackend.h"
#include "application/profileservice.h"

namespace
{
class FakeProfileBackend : public ProfileBackend
{
public:
    explicit FakeProfileBackend(const QString &rootPath, bool seedDefaultProfile = true)
        : rootPath(rootPath)
    {
        if (seedDefaultProfile)
        {
            QFile file(profilePath("default"));
            if (file.open(QIODevice::WriteOnly))
            {
                file.close();
            }
            activeId = QStringLiteral("default");
        }
    }

    QStringList listProfiles() const override
    {
        QStringList result;
        for (const QFileInfo &file : QDir(rootPath).entryInfoList(
                 {"*.ini"},
                 QDir::Files,
                 QDir::Name
             ))
        {
            result << file.baseName();
        }
        return result;
    }

    QString activeProfile() const override
    {
        return activeId;
    }

    bool setActiveProfile(const QString &profileId) const override
    {
        if (!allowActiveProfileChange)
        {
            return false;
        }
        activeId = profileId;
        return true;
    }

    QString profilePath(const QString &profileId) const override
    {
        if (profileId.isEmpty())
        {
            return QString();
        }
        return QDir(rootPath).filePath(profileId + ".ini");
    }

    QString createProfile(
        const QString &requestedName,
        const QString &sourcePath
    ) const override
    {
        const QString id = normalizeProfileId(requestedName);
        if (id.isEmpty())
        {
            return QString();
        }

        const QString targetPath = profilePath(id);
        if (!sourcePath.isEmpty() && QFileInfo::exists(sourcePath))
        {
            return QFile::copy(sourcePath, targetPath) ? id : QString();
        }

        QFile file(targetPath);
        return file.open(QIODevice::WriteOnly | QIODevice::NewOnly) ? id : QString();
    }

    bool renameProfile(
        const QString &oldId,
        const QString &newId
    ) const override
    {
        return QFile::rename(profilePath(oldId), profilePath(newId));
    }

    bool removeProfile(const QString &profileId) const override
    {
        return allowProfileRemoval && QFile::remove(profilePath(profileId));
    }

    QString normalizeProfileId(const QString &name) const override
    {
        return name.trimmed();
    }

    bool silentStartEnabled() const override
    {
        return false;
    }

    void setAutoStartEnabled(bool enabled) const override
    {
        migratedAutoStart = enabled;
    }

    mutable QString activeId;
    mutable bool migratedAutoStart = false;
    bool allowActiveProfileChange = true;
    bool allowProfileRemoval = true;

private:
    QString rootPath;
};

bool managesCurrentProfileAsOneUnit()
{
    QTemporaryDir directory;
    auto backend = std::make_unique<FakeProfileBackend>(directory.path());
    FakeProfileBackend *fake = backend.get();
    ProfileService service(std::move(backend));
    service.settings()->setValue("Credential/Username", "alice");
    service.settings()->sync();

    fake->allowActiveProfileChange = false;
    if (!service.createAndSwitch("blocked").isEmpty()
        || service.currentProfileId() != "default"
        || QFileInfo::exists(fake->profilePath("blocked")))
    {
        qCritical() << "failed activation left a created profile behind";
        return false;
    }
    fake->allowActiveProfileChange = true;

    if (!service.switchTo("missing"))
    {
        // Expected: missing profiles are rejected.
    }
    else
    {
        qCritical() << "missing profile was accepted";
        return false;
    }

    if (service.createAndSwitch("work") != "work"
        || service.currentProfileId() != "work"
        || service.settings()->value("Credential/Username").toString() != "alice")
    {
        qCritical() << "profile creation failed";
        return false;
    }

    fake->allowActiveProfileChange = false;
    QSettings *workSettings = service.settings();
    if (service.renameCurrent("blocked")
        || service.currentProfileId() != "work"
        || service.settings() != workSettings
        || !QFileInfo::exists(fake->profilePath("work"))
        || QFileInfo::exists(fake->profilePath("blocked")))
    {
        qCritical() << "failed activation did not roll back profile rename";
        return false;
    }
    fake->allowActiveProfileChange = true;

    if (!service.renameCurrent("renamed")
        || service.currentProfileId() != "renamed")
    {
        qCritical() << "profile rename failed";
        return false;
    }

    QSettings *renamedSettings = service.settings();
    fake->allowActiveProfileChange = false;
    if (service.removeCurrent()
        || service.currentProfileId() != "renamed"
        || service.settings() != renamedSettings
        || !QFileInfo::exists(fake->profilePath("renamed"))
        || fake->activeId != "renamed")
    {
        qCritical() << "failed fallback activation changed the current profile";
        return false;
    }
    fake->allowActiveProfileChange = true;

    fake->allowProfileRemoval = false;
    if (service.removeCurrent()
        || service.currentProfileId() != "renamed"
        || service.settings() == nullptr
        || service.settings()->fileName() != fake->profilePath("renamed")
        || !QFileInfo::exists(fake->profilePath("renamed"))
        || fake->activeId != "renamed")
    {
        qCritical() << "failed removal changed the current profile";
        return false;
    }

    fake->allowProfileRemoval = true;
    service.migrateAutoStartSetting(true);
    if (!fake->migratedAutoStart
        || !service.removeCurrent()
        || service.currentProfileId() != "default")
    {
        qCritical() << "profile removal or fallback to remaining profile failed";
        return false;
    }

    if (!service.renameProfile("default", "primary")
        || service.currentProfileId() != "primary"
        || !service.removeCurrent()
        || !service.currentProfileId().isEmpty()
        || service.settings() != nullptr
        || !service.allProfileIds().isEmpty())
    {
        qCritical() << "default profile rename or deleting last profile failed";
        return false;
    }
    return true;
}

bool acceptsCustomAsARegularProfileId()
{
    QTemporaryDir directory;
    auto backend = std::make_unique<FakeProfileBackend>(directory.path());
    FakeProfileBackend *fake = backend.get();
    ProfileService service(std::move(backend));
    service.settings()->setValue("Credential/Username", "custom-user");
    service.settings()->sync();

    if (service.createAndSwitch("custom") != "custom"
        || service.usesOverrideConfiguration()
        || service.currentProfileId() != "custom")
    {
        qCritical() << "custom profile creation failed";
        return false;
    }
    if (!service.renameCurrent("renamed")
        || service.currentProfileId() != "renamed")
    {
        qCritical() << "custom profile rename failed";
        return false;
    }
    if (!service.removeCurrent())
    {
        qCritical() << "renamed custom profile removal failed";
        return false;
    }
    return fake->activeId == "default";
}

bool switchesAwayFromAnOverrideNamedCustom()
{
    QTemporaryDir directory;
    const QString overridePath = directory.filePath("override.ini");
    const QString profilesPath = directory.filePath("profiles");
    QDir().mkpath(profilesPath);
    {
        QSettings overrideSettings(overridePath, QSettings::IniFormat);
        overrideSettings.setValue("Credential/Username", "override-user");
        overrideSettings.sync();
    }

    auto backend = std::make_unique<FakeProfileBackend>(profilesPath);
    FakeProfileBackend *fake = backend.get();
    ProfileService service(std::move(backend), overridePath);

    if (!service.usesOverrideConfiguration()
        || service.createAndSwitch("custom") != "custom"
        || service.usesOverrideConfiguration()
        || service.currentProfileId() != "custom"
        || service.settings()->fileName() != fake->profilePath("custom")
        || fake->activeId != "custom")
    {
        qCritical() << "override configuration was confused with profile custom";
        return false;
    }
    return true;
}

bool createsMultiProfilesWithIncrementedPorts()
{
    QTemporaryDir directory;
    auto backend = std::make_unique<FakeProfileBackend>(directory.path(), false);
    ProfileService service(std::move(backend));

    if (!service.allProfileIds().isEmpty()
        || !service.currentProfileId().isEmpty()
        || service.settings() != nullptr)
    {
        qCritical() << "empty backend should start with zero profiles";
        return false;
    }

    const QString vpn1 = service.createProfileFrom("vpn1", "");
    QSettings *vpn1Settings = service.settingsFor("vpn1");
    if (vpn1 != "vpn1"
        || vpn1Settings == nullptr
        || vpn1Settings->value("VPN/SOCKS5Port").toInt() != 11080
        || vpn1Settings->value("VPN/HTTPPort").toInt() != 11081)
    {
        qCritical() << "first profile from empty state did not get default ports 11080/11081";
        return false;
    }
    vpn1Settings->setValue("Common/ConnectAfterStart", true);
    vpn1Settings->setValue("Common/AutoSetProxy", true);
    vpn1Settings->sync();

    const QString vpn2 = service.createProfileFrom("vpn2", "vpn1");
    if (vpn2 != "vpn2" || !service.currentProfileId().isEmpty())
    {
        qCritical() << "createProfileFrom should not force active profile switch";
        return false;
    }

    QSettings *vpn2Settings = service.settingsFor("vpn2");
    if (vpn2Settings == nullptr
        || vpn2Settings->value("VPN/SOCKS5Port").toInt() != 11082
        || vpn2Settings->value("VPN/HTTPPort").toInt() != 11083
        || vpn2Settings->value("Common/ConnectAfterStart").toBool()
        || vpn2Settings->value("Common/AutoSetProxy").toBool())
    {
        qCritical() << "vpn2 ports or defaults were not initialized cleanly";
        return false;
    }

    const QString vpn3 = service.createProfileFrom("vpn3", "vpn1");
    QSettings *vpn3Settings = service.settingsFor("vpn3");
    if (vpn3 != "vpn3"
        || vpn3Settings == nullptr
        || vpn3Settings->value("VPN/SOCKS5Port").toInt() != 11084
        || vpn3Settings->value("VPN/HTTPPort").toInt() != 11085)
    {
        qCritical() << "vpn3 did not skip vpn2 ports";
        return false;
    }

    if (!service.renameProfile("vpn3", "vpn3_renamed")
        || service.settingsFor("vpn3_renamed") == nullptr
        || !service.removeProfile("vpn3_renamed")
        || service.allProfileIds() != QStringList{"vpn1", "vpn2"})
    {
        qCritical() << "non-active profile rename/remove failed";
        return false;
    }
    return true;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    return managesCurrentProfileAsOneUnit()
        && acceptsCustomAsARegularProfileId()
        && switchesAwayFromAnOverrideNamedCustom()
        && createsMultiProfilesWithIncrementedPorts() ? 0 : 1;
}
