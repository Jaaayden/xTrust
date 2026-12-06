#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QEventLoop>
#include <QFile>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include "infrastructure/update/appupdater.h"

namespace
{
ReleaseAsset makeAsset(const QString &name, qint64 size = 1024)
{
    return ReleaseAsset{
        name,
        QStringLiteral("https://example.com/releases/%1").arg(name),
        size
    };
}

bool selectsPlatformAndArchAssets()
{
    ReleaseInfo release;
    release.version = QStringLiteral("2.0.0");
    release.tagName = QStringLiteral("v2.0.0");
    release.assets = {
        makeAsset(QStringLiteral("SHA256SUMS.txt"), 256),
        makeAsset(QStringLiteral("EZ4Connect-v2.0.0-macos-arm64.zip")),
        makeAsset(QStringLiteral("EZ4Connect-v2.0.0-macos-arm64.tar")),
        makeAsset(QStringLiteral("EZ4Connect-v2.0.0-macos-arm64.dmg")),
        makeAsset(QStringLiteral("EZ4Connect-v2.0.0-macos-x64.dmg")),
        makeAsset(QStringLiteral("EZ4Connect-v2.0.0-darwin-x64.dmg.blockmap")),
        makeAsset(QStringLiteral("EZ4Connect-v2.0.0-windows-x64.zip")),
        makeAsset(QStringLiteral("EZ4Connect-v2.0.0-windows-arm64.zip")),
        makeAsset(QStringLiteral("EZ4Connect-v2.0.0-linux-x64.AppImage")),
        makeAsset(QStringLiteral("EZ4Connect-v2.0.0-linux-arm64.AppImage"))
    };

    const auto macArm = AppUpdater::selectReleaseAsset(
        release, AppUpdater::Platform::MacOS, AppUpdater::Arch::Arm64
    );
    const auto macX64 = AppUpdater::selectReleaseAsset(
        release, AppUpdater::Platform::MacOS, AppUpdater::Arch::X64
    );
    const auto winX64 = AppUpdater::selectReleaseAsset(
        release, AppUpdater::Platform::Windows, AppUpdater::Arch::X64
    );
    const auto winArm = AppUpdater::selectReleaseAsset(
        release, AppUpdater::Platform::Windows, AppUpdater::Arch::Arm64
    );
    const auto linuxX64 = AppUpdater::selectReleaseAsset(
        release, AppUpdater::Platform::Linux, AppUpdater::Arch::X64
    );
    const auto linuxArm = AppUpdater::selectReleaseAsset(
        release, AppUpdater::Platform::Linux, AppUpdater::Arch::Arm64
    );

    if (!macArm.has_value() || macArm->name != QStringLiteral("EZ4Connect-v2.0.0-macos-arm64.dmg")
        || !macX64.has_value() || macX64->name != QStringLiteral("EZ4Connect-v2.0.0-macos-x64.dmg")
        || !winX64.has_value() || winX64->name != QStringLiteral("EZ4Connect-v2.0.0-windows-x64.zip")
        || !winArm.has_value() || winArm->name != QStringLiteral("EZ4Connect-v2.0.0-windows-arm64.zip")
        || !linuxX64.has_value() || linuxX64->name != QStringLiteral("EZ4Connect-v2.0.0-linux-x64.AppImage")
        || !linuxArm.has_value() || linuxArm->name != QStringLiteral("EZ4Connect-v2.0.0-linux-arm64.AppImage"))
    {
        qCritical() << "selectsPlatformAndArchAssets primary assertions failed";
        return false;
    }

    // Verify macOS fallback order: .tar before .zip, and darwin does not match Windows.
    ReleaseInfo fallbackRelease;
    fallbackRelease.assets = {
        makeAsset(QStringLiteral("EZ4Connect-darwin-x64.zip")),
        makeAsset(QStringLiteral("EZ4Connect-darwin-x64.tar"))
    };
    const auto macTar = AppUpdater::selectReleaseAsset(
        fallbackRelease, AppUpdater::Platform::MacOS, AppUpdater::Arch::X64
    );
    const auto winMustNotMatchDarwin = AppUpdater::selectReleaseAsset(
        fallbackRelease, AppUpdater::Platform::Windows, AppUpdater::Arch::X64
    );
    if (!macTar.has_value() || macTar->name != QStringLiteral("EZ4Connect-darwin-x64.tar")
        || winMustNotMatchDarwin.has_value())
    {
        qCritical() << "selectsPlatformAndArchAssets fallback/darwin-win assertions failed";
        return false;
    }

    const auto checksums = AppUpdater::findChecksumsAsset(release);
    if (!checksums.has_value() || checksums->name != QStringLiteral("SHA256SUMS.txt"))
    {
        qCritical() << "findChecksumsAsset failed";
        return false;
    }

    return true;
}

bool parsesAndVerifiesSha256()
{
    const QByteArray sumsContent =
        "# comment line\r\n"
        "ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789  ./dist/EZ4Connect-v2.0.0-macos-arm64.dmg\r\n"
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef *EZ4Connect-v2.0.0-windows-x64.zip\n"
        "not-a-valid-line\n";

    const QMap<QString, QString> parsed = AppUpdater::parseSha256Sums(sumsContent);
    if (parsed.value(QStringLiteral("EZ4Connect-v2.0.0-macos-arm64.dmg"))
            != QStringLiteral("abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789")
        || parsed.value(QStringLiteral("EZ4Connect-v2.0.0-windows-x64.zip"))
            != QStringLiteral("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"))
    {
        qCritical() << "parseSha256Sums failed";
        return false;
    }

    QTemporaryDir tempDir;
    if (!tempDir.isValid())
    {
        qCritical() << "Failed to create QTemporaryDir";
        return false;
    }

    const QString filePath = tempDir.filePath(QStringLiteral("payload.bin"));
    QByteArray payload(150000, 'A');
    payload.replace(70000, 10, "EZ4Connect");
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly) || file.write(payload) != payload.size())
    {
        qCritical() << "Failed to write temp payload";
        return false;
    }
    file.close();

    const QString expectedDigest = QString::fromLatin1(
        QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex()
    );

    QString errorMessage;
    if (!AppUpdater::verifySha256(filePath, expectedDigest.toUpper(), &errorMessage))
    {
        qCritical() << "verifySha256 expected true, got error:" << errorMessage;
        return false;
    }

    if (AppUpdater::verifySha256(filePath, QString(64, '0'), &errorMessage)
        || errorMessage.isEmpty())
    {
        qCritical() << "verifySha256 expected mismatch failure";
        return false;
    }

    if (AppUpdater::verifySha256(filePath, QStringLiteral("short"), &errorMessage))
    {
        qCritical() << "verifySha256 expected invalid format failure";
        return false;
    }

    if (AppUpdater::verifySha256(tempDir.filePath(QStringLiteral("missing.bin")), expectedDigest, &errorMessage))
    {
        qCritical() << "verifySha256 expected missing file failure";
        return false;
    }

    return true;
}

bool verifiesInstallScriptSafetyAndQuoting()
{
    const QString trickyPath = QStringLiteral("/tmp/O'Brien $(touch pwn)/EZ4Connect's.dmg");
    const QString quotedShell = AppUpdater::shellQuote(trickyPath);
    if (quotedShell != QStringLiteral("'/tmp/O'\"'\"'Brien $(touch pwn)/EZ4Connect'\"'\"'s.dmg'"))
    {
        qCritical() << "shellQuote mismatch:" << quotedShell;
        return false;
    }

    const QString quotedPs = AppUpdater::powerShellQuote(QStringLiteral("C:\\O'Brien\\app.zip"));
    if (quotedPs != QStringLiteral("'C:\\O''Brien\\app.zip'"))
    {
        qCritical() << "powerShellQuote mismatch:" << quotedPs;
        return false;
    }

    if (AppUpdater::macAppBundlePathFromAppDir(QStringLiteral("/Applications/EZ4Connect.app/Contents/MacOS"))
            != QStringLiteral("/Applications/EZ4Connect.app")
        || !AppUpdater::macAppBundlePathFromAppDir(QStringLiteral("/Users/dev/build")).isEmpty()
        || !AppUpdater::isMacAppTranslocated(QStringLiteral("/private/var/folders/xx/T/AppTranslocation/1234/d/EZ4Connect.app"))
        || AppUpdater::isMacAppTranslocated(QStringLiteral("/Applications/EZ4Connect.app")))
    {
        qCritical() << "macOS bundle path or translocation check failed";
        return false;
    }

    const QString macDmgScript = AppUpdater::buildMacInstallScript(
        4242,
        QStringLiteral("/tmp/O'Brien/update.dmg"),
        QStringLiteral("/Applications/EZ4 Connect.app"),
        QStringLiteral("/tmp/staging dir")
    );
    if (!macDmgScript.contains(QStringLiteral("PID=4242"))
        || !macDmgScript.contains(QStringLiteral("kill -0 \"$PID\""))
        || !macDmgScript.contains(QStringLiteral("hdiutil attach -nobrowse"))
        || !macDmgScript.contains(QStringLiteral("hdiutil detach"))
        || !macDmgScript.contains(QStringLiteral("ditto \"$SRC_APP\" \"$NEW_APP\""))
        || !macDmgScript.contains(QStringLiteral("BACKUP_APP"))
        || !macDmgScript.contains(QStringLiteral("open -n \"$TARGET_APP\""))
        || !macDmgScript.contains(QStringLiteral("'/tmp/O'\"'\"'Brien/update.dmg'")))
    {
        qCritical() << "buildMacInstallScript (.dmg) missing expected safety/quoting";
        return false;
    }

    const QString macTarScript = AppUpdater::buildMacInstallScript(
        4242,
        QStringLiteral("/tmp/update.tar"),
        QStringLiteral("/Applications/EZ4Connect.app"),
        QStringLiteral("/tmp/staging")
    );
    if (!macTarScript.contains(QStringLiteral("tar -xf \"$PKG\" -C \"$EXTRACT_DIR\"")))
    {
        qCritical() << "buildMacInstallScript (.tar) missing tar command";
        return false;
    }

    const QString macZipScript = AppUpdater::buildMacInstallScript(
        4242,
        QStringLiteral("/tmp/update.zip"),
        QStringLiteral("/Applications/EZ4Connect.app"),
        QStringLiteral("/tmp/staging")
    );
    if (!macZipScript.contains(QStringLiteral("ditto -xk \"$PKG\" \"$EXTRACT_DIR\"")))
    {
        qCritical() << "buildMacInstallScript (.zip) missing ditto -xk command";
        return false;
    }

    const QString winScript = AppUpdater::buildWindowsInstallScript(
        5150,
        QStringLiteral("C:\\Temp\\O'Brien\\update.zip"),
        QStringLiteral("C:\\Users\\Test\\EZ4Connect"),
        QStringLiteral("EZ4Connect.exe"),
        QStringLiteral("C:\\Temp\\staging")
    );
    if (!winScript.contains(QStringLiteral("$targetPid = 5150"))
        || !winScript.contains(QStringLiteral("Get-Process -Id $targetPid"))
        || !winScript.contains(QStringLiteral("Expand-Archive"))
        || !winScript.contains(QStringLiteral("Copy-Item"))
        || !winScript.contains(QStringLiteral("Start-Process -FilePath $targetExe"))
        || !winScript.contains(QStringLiteral("'C:\\Temp\\O''Brien\\update.zip'")))
    {
        qCritical() << "buildWindowsInstallScript missing expected safety/quoting";
        return false;
    }

    const QString linuxScript = AppUpdater::buildLinuxInstallScript(
        6160,
        QStringLiteral("/tmp/O'Brien/new.AppImage"),
        QStringLiteral("/home/user/Apps/EZ4Connect.AppImage"),
        QStringLiteral("/tmp/staging")
    );
    if (!linuxScript.contains(QStringLiteral("PID=6160"))
        || !linuxScript.contains(QStringLiteral("kill -0 \"$PID\""))
        || !linuxScript.contains(QStringLiteral("chmod +x \"$PKG\""))
        || !linuxScript.contains(QStringLiteral("mv -f \"$PKG\" \"$TARGET_APPIMAGE\""))
        || !linuxScript.contains(QStringLiteral("'/tmp/O'\"'\"'Brien/new.AppImage'")))
    {
        qCritical() << "buildLinuxInstallScript missing expected safety/quoting";
        return false;
    }

    AppUpdater updater;
    QString launchError;
    if (updater.launchInstallerAndExit(QStringLiteral("/nonexistent/path/pkg.dmg"), &launchError)
        || launchError.isEmpty())
    {
        qCritical() << "launchInstallerAndExit should reject missing package";
        return false;
    }

    return true;
}

bool downloadsAndVerifiesFromLocalHttpServer()
{
    const QByteArray packageBytes("EZ4Connect-installer-binary-content-1234567890");
    const QString validSha = QString::fromLatin1(
        QCryptographicHash::hash(packageBytes, QCryptographicHash::Sha256).toHex()
    );

    const AppUpdater::Platform platform = AppUpdater::currentPlatform();
    const AppUpdater::Arch arch = AppUpdater::currentArch();
    if (platform == AppUpdater::Platform::Unsupported || arch == AppUpdater::Arch::Unknown)
    {
        return true;
    }

    QString assetName;
    if (platform == AppUpdater::Platform::MacOS)
    {
        assetName = QStringLiteral("EZ4Connect-v9.9.9-macos-%1.dmg")
            .arg(arch == AppUpdater::Arch::Arm64 ? QStringLiteral("arm64") : QStringLiteral("x64"));
    }
    else if (platform == AppUpdater::Platform::Windows)
    {
        assetName = QStringLiteral("EZ4Connect-v9.9.9-windows-%1.zip")
            .arg(arch == AppUpdater::Arch::Arm64 ? QStringLiteral("arm64") : QStringLiteral("x64"));
    }
    else
    {
        assetName = QStringLiteral("EZ4Connect-v9.9.9-linux-%1.AppImage")
            .arg(arch == AppUpdater::Arch::Arm64 ? QStringLiteral("arm64") : QStringLiteral("x64"));
    }

    QByteArray sumsPayload = QStringLiteral("%1  %2\n").arg(validSha, assetName).toUtf8();

    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0))
    {
        qCritical() << "QTcpServer failed to listen";
        return false;
    }

    QObject::connect(&server, &QTcpServer::newConnection, &server, [&]()
    {
        while (QTcpSocket *socket = server.nextPendingConnection())
        {
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket]()
            {
                const QByteArray request = socket->readAll();
                const QByteArray body = request.contains("GET /SHA256SUMS.txt")
                    ? sumsPayload
                    : packageBytes;
                const QByteArray response =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
                    "Connection: close\r\n\r\n" + body;
                socket->write(response);
                socket->flush();
                socket->disconnectFromHost();
            });
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        }
    });

    const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    ReleaseInfo release;
    release.version = QStringLiteral("9.9.9");
    release.tagName = QStringLiteral("v9.9.9");
    release.assets = {
        ReleaseAsset{assetName, baseUrl + "/" + assetName, packageBytes.size()},
        ReleaseAsset{QStringLiteral("SHA256SUMS.txt"), baseUrl + "/SHA256SUMS.txt", sumsPayload.size()}
    };

    // Case 1: Matching SHA256 succeeds
    {
        AppUpdater updater;
        QEventLoop loop;
        QString readyPath;
        QString failReason;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        QObject::connect(&updater, &AppUpdater::readyToInstall, &loop, [&](const QString &path)
        {
            readyPath = path;
            loop.quit();
        });
        QObject::connect(&updater, &AppUpdater::failed, &loop, [&](const QString &error)
        {
            failReason = error;
            loop.quit();
        });

        timeout.start(5000);
        updater.startDownload(release);
        loop.exec();

        if (readyPath.isEmpty() || !failReason.isEmpty() || !QFile::exists(readyPath))
        {
            qCritical() << "Local download test failed:" << failReason << readyPath;
            return false;
        }
    }

    // Case 2: Mismatched SHA256 fails cleanly
    sumsPayload = QStringLiteral("%1  %2\n").arg(QString(64, '0'), assetName).toUtf8();
    {
        AppUpdater updater;
        QEventLoop loop;
        QString readyPath;
        QString failReason;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        QObject::connect(&updater, &AppUpdater::readyToInstall, &loop, [&](const QString &path)
        {
            readyPath = path;
            loop.quit();
        });
        QObject::connect(&updater, &AppUpdater::failed, &loop, [&](const QString &error)
        {
            failReason = error;
            loop.quit();
        });

        timeout.start(5000);
        updater.startDownload(release);
        loop.exec();

        if (!readyPath.isEmpty() || failReason.isEmpty())
        {
            qCritical() << "Local download mismatch test should have failed";
            return false;
        }
    }

    return true;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    return selectsPlatformAndArchAssets()
        && parsesAndVerifiesSha256()
        && verifiesInstallScriptSafetyAndQuoting()
        && downloadsAndVerifiesFromLocalHttpServer() ? 0 : 1;
}
