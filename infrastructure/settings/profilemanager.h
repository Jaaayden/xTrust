#ifndef PROFILEMANAGER_H
#define PROFILEMANAGER_H

#include <QString>
#include <QStringList>

#include "application/profilebackend.h"

class ProfileManager : public ProfileBackend
{
public:
    /**
     * @brief Constructs a profile manager rooted at @p storageRoot, optionally
     *        importing configuration files once from @p legacyAppRoot.
     */
    explicit ProfileManager(
        const QString &storageRoot = {},
        const QString &legacyAppRoot = {}
    );

    QStringList listProfiles() const override;

    QString activeProfile() const override;

    bool setActiveProfile(const QString &profileId) const override;

    QString profilePath(const QString &profileId) const override;

    QString createProfile(
        const QString &requestedName,
        const QString &sourcePath = QString()
    ) const override;

    bool renameProfile(const QString &oldId, const QString &newId) const override;

    bool removeProfile(const QString &profileId) const override;

    QString normalizeProfileId(const QString &name) const override;

    bool autoStartEnabled() const;

    void setAutoStartEnabled(bool enabled) const override;

    bool silentStartEnabled() const override;

    void setSilentStartEnabled(bool enabled) const;

    bool showTrayIconEnabled() const;

    void setShowTrayIconEnabled(bool enabled) const;

    bool showDockIconEnabled() const;

    void setShowDockIconEnabled(bool enabled) const;

    bool checkUpdateAfterStartEnabled() const;

    void setCheckUpdateAfterStartEnabled(bool enabled) const;

    bool suppressProxyOverrideWarningEnabled() const;

    void setSuppressProxyOverrideWarningEnabled(bool enabled) const;

    /**
     * @brief Copies legacy app config files non-destructively when the current
     *        config root has no profiles, state.ini, or config.ini yet.
     */
    void migrateLegacyAppConfig(const QString &legacyRootPath) const;

private:
    QString configRootPath;
    QString profilesPath;
    QString statePath;
    QString legacyDefaultProfilePath;

    QString ensureUniqueProfileId(const QString &baseId) const;

    void ensureStorage() const;

    void migrateLegacyDefaultProfile() const;
};

#endif //PROFILEMANAGER_H
