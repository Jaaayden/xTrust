#ifndef SETTINGSMIGRATOR_H
#define SETTINGSMIGRATOR_H

class QSettings;

enum class SettingsMigrationAction
{
    None,
    MigrateAutoStart,
    RecommendReset
};

class SettingsMigrator
{
public:
    static void migrateLegacyVpnGroup(QSettings &settings);
    static void importFrom(const QSettings &source, QSettings &target);
    static SettingsMigrationAction prepare(QSettings &settings);
    static void finish(QSettings &settings, bool resetToDefaults);
};

#endif // SETTINGSMIGRATOR_H
