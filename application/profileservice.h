#ifndef PROFILESERVICE_H
#define PROFILESERVICE_H

#include <QHash>
#include <QObject>
#include <QStringList>

#include <memory>

class ProfileBackend;
class QSettings;

class ProfileService : public QObject
{
    Q_OBJECT

public:
    explicit ProfileService(
        std::unique_ptr<ProfileBackend> backend,
        const QString &overrideConfigPath = {},
        QObject *parent = nullptr
    );
    ~ProfileService() override;

    QSettings *settings() const;
    QSettings *settingsFor(const QString &profileId);
    QString currentProfileId() const;
    QStringList profiles() const;
    QStringList allProfileIds() const;
    QString displayName(const QString &profileId) const;
    bool usesOverrideConfiguration() const;

    bool switchTo(const QString &profileId);
    QString createProfileFrom(
        const QString &requestedName,
        const QString &sourceProfileId
    );
    QString createBlankProfile(const QString &requestedName);
    QString createAndSwitch(const QString &requestedName);
    bool renameProfile(const QString &oldId, const QString &newProfileId);
    bool renameCurrent(const QString &newProfileId);
    bool removeProfile(const QString &profileId);
    bool removeCurrent();

    QString normalizeProfileId(const QString &name) const;
    bool silentStartEnabled() const;
    void migrateAutoStartSetting(bool enabled);

signals:
    void profilesChanged();

private:
    void releaseCachedSettings(const QString &profileId);

    std::unique_ptr<ProfileBackend> profileBackend;
    QHash<QString, QSettings *> settingsCache;
    QSettings *currentSettings;
    QSettings *overrideSettings = nullptr;
    QString currentId;
    bool overrideConfiguration;
};

#endif // PROFILESERVICE_H
