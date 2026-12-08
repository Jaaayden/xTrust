#include "application/profilebackup.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSettings>
#include <QTemporaryFile>

#include "application/settingsmigrator.h"

namespace
{
void setError(QString *errorMessage, const QString &message)
{
    if (errorMessage != nullptr)
    {
        *errorMessage = message;
    }
}
} // namespace

namespace ProfileBackup
{
bool isSecretKey(const QString &key)
{
    return key == QLatin1String("Credential/Password")
        || key == QLatin1String("Credential/TOTPSecret")
        || key == QLatin1String("Credential/CertPassword");
}

QMap<QString, QVariant> readSettings(
    const QSettings &settings,
    bool includeSecrets
)
{
    QMap<QString, QVariant> result;
    const QStringList keys = settings.allKeys();
    for (const QString &key : keys)
    {
        if (!includeSecrets && isSecretKey(key))
        {
            continue;
        }
        result.insert(key, settings.value(key));
    }
    return result;
}

bool exportSingleIni(
    const QSettings &source,
    const QString &filePath,
    bool includeSecrets,
    QString *errorMessage
)
{
    if (filePath.trimmed().isEmpty())
    {
        setError(errorMessage, QStringLiteral("导出路径不能为空。"));
        return false;
    }

    const QFileInfo fileInfo(filePath);
    if (!QDir().mkpath(fileInfo.absolutePath()))
    {
        setError(errorMessage, QStringLiteral("无法创建目标目录。"));
        return false;
    }
    if (fileInfo.exists() && !QFile::remove(filePath))
    {
        setError(errorMessage, QStringLiteral("无法覆盖已有文件。"));
        return false;
    }

    const QMap<QString, QVariant> values = readSettings(source, includeSecrets);
    QSettings target(filePath, QSettings::IniFormat);
    target.clear();
    for (auto it = values.cbegin(); it != values.cend(); ++it)
    {
        target.setValue(it.key(), it.value());
    }
    target.sync();

    if (target.status() != QSettings::NoError)
    {
        setError(errorMessage, QStringLiteral("写入 INI 配置文件失败。"));
        return false;
    }
    return true;
}

bool exportBundleJson(
    const QList<ProfileBackupItem> &items,
    const QString &filePath,
    bool includeSecrets,
    QString *errorMessage
)
{
    if (filePath.trimmed().isEmpty())
    {
        setError(errorMessage, QStringLiteral("导出路径不能为空。"));
        return false;
    }
    if (items.isEmpty())
    {
        setError(errorMessage, QStringLiteral("没有可导出的配置。"));
        return false;
    }

    QJsonArray profilesArray;
    for (const ProfileBackupItem &item : items)
    {
        QJsonObject settingsObj;
        for (auto it = item.values.cbegin(); it != item.values.cend(); ++it)
        {
            if (!includeSecrets && isSecretKey(it.key()))
            {
                continue;
            }
            settingsObj.insert(it.key(), QJsonValue::fromVariant(it.value()));
        }

        QJsonObject profileObj;
        profileObj.insert(QStringLiteral("id"), item.profileId);
        profileObj.insert(QStringLiteral("settings"), settingsObj);
        profilesArray.append(profileObj);
    }

    QJsonObject root;
    root.insert(QStringLiteral("format"), QStringLiteral("xTrust-profiles-backup"));
    root.insert(QStringLiteral("version"), 1);
    root.insert(
        QStringLiteral("exportedAt"),
        QDateTime::currentDateTimeUtc().toString(Qt::ISODate)
    );
    root.insert(QStringLiteral("profiles"), profilesArray);

    const QFileInfo fileInfo(filePath);
    if (!QDir().mkpath(fileInfo.absolutePath()))
    {
        setError(errorMessage, QStringLiteral("无法创建目标目录。"));
        return false;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        setError(errorMessage, QStringLiteral("无法写入备份文件：%1").arg(file.errorString()));
        return false;
    }

    const QByteArray jsonBytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(jsonBytes) != jsonBytes.size() || !file.flush())
    {
        setError(errorMessage, QStringLiteral("写入备份文件失败：%1").arg(file.errorString()));
        return false;
    }
    return true;
}

bool inspectBackupFile(
    const QString &filePath,
    QList<ProfileBackupItem> &outItems,
    QString *errorMessage
)
{
    outItems.clear();

    const QFileInfo fileInfo(filePath);
    if (filePath.trimmed().isEmpty() || !fileInfo.exists() || !fileInfo.isFile())
    {
        setError(errorMessage, QStringLiteral("备份文件不存在或不可读取。"));
        return false;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        setError(errorMessage, QStringLiteral("无法打开备份文件：%1").arg(file.errorString()));
        return false;
    }
    const QByteArray rawBytes = file.readAll();
    file.close();

    const QByteArray trimmedBytes = rawBytes.trimmed();
    const bool looksLikeJson =
        fileInfo.suffix().compare(QStringLiteral("json"), Qt::CaseInsensitive) == 0
        || trimmedBytes.startsWith('{');

    if (looksLikeJson)
    {
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(rawBytes, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        {
            setError(errorMessage, QStringLiteral("JSON 备份文件格式无效。"));
            return false;
        }

        const QJsonObject root = doc.object();
        if (root.value(QStringLiteral("format")).toString()
                != QLatin1String("xTrust-profiles-backup")
            || !root.value(QStringLiteral("profiles")).isArray())
        {
            setError(errorMessage, QStringLiteral("不是有效的 xTrust 多配置备份文件。"));
            return false;
        }

        const QJsonArray profilesArray = root.value(QStringLiteral("profiles")).toArray();
        for (const QJsonValue &entryValue : profilesArray)
        {
            if (!entryValue.isObject())
            {
                continue;
            }
            const QJsonObject profileObj = entryValue.toObject();
            const QJsonObject settingsObj = profileObj.value(QStringLiteral("settings")).toObject();

            ProfileBackupItem item;
            item.profileId = profileObj.value(QStringLiteral("id")).toString().trimmed();
            if (item.profileId.isEmpty())
            {
                item.profileId = QStringLiteral("profile");
            }
            for (auto it = settingsObj.constBegin(); it != settingsObj.constEnd(); ++it)
            {
                item.values.insert(it.key(), it.value().toVariant());
            }
            if (!item.values.isEmpty())
            {
                outItems.append(item);
            }
        }

        if (outItems.isEmpty())
        {
            setError(errorMessage, QStringLiteral("备份文件中未包含有效的 VPN 配置。"));
            return false;
        }
        return true;
    }

    const QSettings iniSettings(filePath, QSettings::IniFormat);
    if (iniSettings.status() != QSettings::NoError)
    {
        setError(errorMessage, QStringLiteral("无法解析 INI 配置文件。"));
        return false;
    }

    ProfileBackupItem item;
    item.values = readSettings(iniSettings, true);
    if (item.values.isEmpty())
    {
        setError(errorMessage, QStringLiteral("配置文件内容为空或格式无效。"));
        return false;
    }

    item.profileId = fileInfo.completeBaseName().trimmed();
    if (item.profileId.isEmpty())
    {
        item.profileId = QStringLiteral("imported");
    }
    outItems.append(item);
    return true;
}

void applyImportedItem(
    const ProfileBackupItem &item,
    QSettings &target
)
{
    QTemporaryFile tempFile;
    if (!tempFile.open())
    {
        return;
    }
    const QString tempPath = tempFile.fileName();
    tempFile.close();

    QSettings source(tempPath, QSettings::IniFormat);
    source.clear();
    for (auto it = item.values.cbegin(); it != item.values.cend(); ++it)
    {
        source.setValue(it.key(), it.value());
    }
    source.sync();

    target.clear();
    SettingsMigrator::importFrom(source, target);
}
} // namespace ProfileBackup
