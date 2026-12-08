#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>

#include "application/applicationconstants.h"
#include "application/defaultsettings.h"
#include "application/profilebackup.h"

namespace
{
bool testSingleIniExportAndImportWithSecretControl()
{
    QTemporaryDir tempDir;
    const QString srcPath = QDir(tempDir.path()).filePath(QStringLiteral("work.ini"));
    QSettings source(srcPath, QSettings::IniFormat);
    DefaultSettings::reset(source);
    source.setValue("VPN/ServerAddress", "vpn.work.example");
    source.setValue("VPN/SOCKS5Port", 11082);
    source.setValue("Credential/Username", "alice");
    source.setValue("Credential/Password", "c2VjcmV0");
    source.setValue("Credential/TOTPSecret", "JBSWY3DPEHPK3PXP");
    source.setValue("Credential/CertPassword", "Y2VydA==");
    source.sync();

    const QString safeIniPath = QDir(tempDir.path()).filePath(QStringLiteral("work-safe.ini"));
    QString err;
    if (!ProfileBackup::exportSingleIni(source, safeIniPath, false, &err))
    {
        qCritical() << "exportSingleIni(false) failed:" << err;
        return false;
    }

    QList<ProfileBackupItem> inspected;
    if (!ProfileBackup::inspectBackupFile(safeIniPath, inspected, &err) || inspected.size() != 1)
    {
        qCritical() << "inspectBackupFile on safe INI failed:" << err;
        return false;
    }
    if (inspected.first().profileId != QLatin1String("work-safe"))
    {
        qCritical() << "Unexpected profileId from INI filename:" << inspected.first().profileId;
        return false;
    }

    const QString dstPath = QDir(tempDir.path()).filePath(QStringLiteral("imported-safe.ini"));
    QSettings targetSafe(dstPath, QSettings::IniFormat);
    ProfileBackup::applyImportedItem(inspected.first(), targetSafe);

    if (targetSafe.value("VPN/ServerAddress").toString() != QLatin1String("vpn.work.example")
        || targetSafe.value("VPN/SOCKS5Port").toInt() != 11082
        || targetSafe.value("Credential/Username").toString() != QLatin1String("alice")
        || !targetSafe.value("Credential/Password").toString().isEmpty()
        || !targetSafe.value("Credential/TOTPSecret").toString().isEmpty()
        || !targetSafe.value("Credential/CertPassword").toString().isEmpty())
    {
        qCritical() << "Safe INI round-trip did not strip secrets or lost fields";
        return false;
    }

    const QString fullIniPath = QDir(tempDir.path()).filePath(QStringLiteral("work-full.ini"));
    if (!ProfileBackup::exportSingleIni(source, fullIniPath, true, &err))
    {
        qCritical() << "exportSingleIni(true) failed:" << err;
        return false;
    }
    const QSettings exportedFull(fullIniPath, QSettings::IniFormat);
    if (exportedFull.value("Credential/Password").toString() != QLatin1String("c2VjcmV0")
        || exportedFull.value("Credential/TOTPSecret").toString() != QLatin1String("JBSWY3DPEHPK3PXP"))
    {
        qCritical() << "Full INI export lost credentials";
        return false;
    }
    return true;
}

bool testSelectiveAndFullJsonBundleRoundTrip()
{
    QTemporaryDir tempDir;

    QSettings campus(QDir(tempDir.path()).filePath(QStringLiteral("campus.ini")), QSettings::IniFormat);
    DefaultSettings::reset(campus);
    campus.setValue("VPN/ServerAddress", "vpn.campus.example");
    campus.setValue("VPN/CustomProxyDomain", "a.example,b.example");
    campus.setValue("Credential/Username", "stu1");
    campus.setValue("Credential/Password", "cGFzcw==");
    campus.sync();

    QSettings lab(QDir(tempDir.path()).filePath(QStringLiteral("lab.ini")), QSettings::IniFormat);
    DefaultSettings::reset(lab);
    lab.setValue("VPN/ServerAddress", "vpn.lab.example");
    lab.setValue("VPN/SOCKS5Port", 11084);
    lab.sync();

    const QList<ProfileBackupItem> bundle{
        {QStringLiteral("campus"), ProfileBackup::readSettings(campus, true)},
        {QStringLiteral("lab"), ProfileBackup::readSettings(lab, true)},
    };
    const QString jsonPath = QDir(tempDir.path()).filePath(QStringLiteral("backup.json"));
    QString err;
    if (!ProfileBackup::exportBundleJson(bundle, jsonPath, true, &err))
    {
        qCritical() << "exportBundleJson failed:" << err;
        return false;
    }

    QList<ProfileBackupItem> parsed;
    if (!ProfileBackup::inspectBackupFile(jsonPath, parsed, &err) || parsed.size() != 2)
    {
        qCritical() << "inspectBackupFile on JSON failed:" << err;
        return false;
    }
    if (parsed.at(0).profileId != QLatin1String("campus")
        || parsed.at(1).profileId != QLatin1String("lab"))
    {
        qCritical() << "JSON backup did not preserve profile IDs";
        return false;
    }

    QSettings restoredCampus(QDir(tempDir.path()).filePath(QStringLiteral("restored_campus.ini")), QSettings::IniFormat);
    ProfileBackup::applyImportedItem(parsed.at(0), restoredCampus);
    if (restoredCampus.value("VPN/ServerAddress").toString() != QLatin1String("vpn.campus.example")
        || restoredCampus.value("VPN/CustomProxyDomain").toStringList() != QStringList({QStringLiteral("a.example"), QStringLiteral("b.example")})
        && restoredCampus.value("VPN/CustomProxyDomain").toString() != QLatin1String("a.example,b.example"))
    {
        qCritical() << "JSON bundle restore lost CustomProxyDomain or ServerAddress";
        return false;
    }

    const QString subsetJsonPath = QDir(tempDir.path()).filePath(QStringLiteral("subset-no-secret.json"));
    if (!ProfileBackup::exportBundleJson({bundle.first()}, subsetJsonPath, false, &err))
    {
        qCritical() << "exportBundleJson subset failed:" << err;
        return false;
    }
    QList<ProfileBackupItem> subsetParsed;
    if (!ProfileBackup::inspectBackupFile(subsetJsonPath, subsetParsed, &err)
        || subsetParsed.size() != 1
        || subsetParsed.first().values.contains(QStringLiteral("Credential/Password")))
    {
        qCritical() << "Selective no-secret JSON backup failed";
        return false;
    }

    return true;
}

bool testLegacyZjuIniImportMigratesCleanly()
{
    QTemporaryDir tempDir;
    const QString legacyPath = QDir(tempDir.path()).filePath(QStringLiteral("legacy.ini"));
    QFile file(legacyPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        qCritical() << "Failed to create legacy INI fixture";
        return false;
    }
    file.write(
        "[ZJUConnect]\n"
        "ServerAddress=vpn.legacy.example\n"
        "ZJUDefault=true\n"
        "DisableZJUDNS=true\n"
        "[Common]\n"
        "ConfigVersion=8\n"
    );
    file.close();

    QList<ProfileBackupItem> items;
    QString err;
    if (!ProfileBackup::inspectBackupFile(legacyPath, items, &err) || items.size() != 1)
    {
        qCritical() << "inspectBackupFile failed on legacy INI:" << err;
        return false;
    }

    const QString targetPath = QDir(tempDir.path()).filePath(QStringLiteral("migrated.ini"));
    QSettings target(targetPath, QSettings::IniFormat);
    ProfileBackup::applyImportedItem(items.first(), target);

    if (target.value("VPN/ServerAddress").toString() != QLatin1String("vpn.legacy.example")
        || !target.value("VPN/DisableRemoteDNS").toBool()
        || target.contains("VPN/ZJUDefault")
        || target.contains("VPN/DisableZJUDNS")
        || target.contains("ZJUConnect/ServerAddress")
        || target.value("Common/ConfigVersion").toInt() != ApplicationConstants::ConfigVersion)
    {
        qCritical() << "Legacy import did not migrate cleanly to VPN group";
        return false;
    }
    return true;
}
} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    return testSingleIniExportAndImportWithSecretControl()
        && testSelectiveAndFullJsonBundleRoundTrip()
        && testLegacyZjuIniImportMigratesCleanly() ? 0 : 1;
}
