#ifndef PROFILEBACKUP_H
#define PROFILEBACKUP_H

#include <QList>
#include <QMap>
#include <QString>
#include <QVariant>

class QSettings;

struct ProfileBackupItem
{
    QString profileId;
    QMap<QString, QVariant> values;
};

namespace ProfileBackup
{
bool isSecretKey(const QString &key);

QMap<QString, QVariant> readSettings(
    const QSettings &settings,
    bool includeSecrets
);

bool exportSingleIni(
    const QSettings &source,
    const QString &filePath,
    bool includeSecrets,
    QString *errorMessage = nullptr
);

bool exportBundleJson(
    const QList<ProfileBackupItem> &items,
    const QString &filePath,
    bool includeSecrets,
    QString *errorMessage = nullptr
);

bool inspectBackupFile(
    const QString &filePath,
    QList<ProfileBackupItem> &outItems,
    QString *errorMessage = nullptr
);

void applyImportedItem(
    const ProfileBackupItem &item,
    QSettings &target
);
} // namespace ProfileBackup

#endif // PROFILEBACKUP_H
