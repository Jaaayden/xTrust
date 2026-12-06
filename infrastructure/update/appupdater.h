#ifndef APPUPDATER_H
#define APPUPDATER_H

#include <QByteArray>
#include <QFutureWatcher>
#include <QMap>
#include <QObject>
#include <QString>

#include <memory>
#include <optional>

#include "infrastructure/update/updatechecker.h"

class QFile;
class QNetworkAccessManager;
class QNetworkReply;
class QTemporaryDir;

class AppUpdater : public QObject
{
    Q_OBJECT

public:
    enum class Platform
    {
        MacOS,
        Windows,
        Linux,
        Unsupported
    };

    enum class Arch
    {
        Arm64,
        X64,
        Unknown
    };

    explicit AppUpdater(QObject *parent = nullptr);
    ~AppUpdater() override;

    void startDownload(const ReleaseInfo &release);
    void cancel();
    bool launchInstallerAndExit(
        const QString &packagePath,
        QString *errorMessage = nullptr
    );

    bool isBusy() const;
    QString downloadedFilePath() const;
    std::optional<ReleaseAsset> selectedAsset() const;

    static Platform currentPlatform();
    static Arch currentArch();
    static std::optional<ReleaseAsset> selectReleaseAsset(
        const ReleaseInfo &release,
        Platform platform = currentPlatform(),
        Arch arch = currentArch()
    );
    static std::optional<ReleaseAsset> findChecksumsAsset(
        const ReleaseInfo &release
    );
    static QMap<QString, QString> parseSha256Sums(const QByteArray &content);
    static std::optional<QString> sha256ForFile(
        const QString &filePath,
        QString *errorMessage = nullptr
    );
    static bool verifySha256(
        const QString &filePath,
        const QString &expectedHexDigest,
        QString *errorMessage = nullptr
    );

    static QString shellQuote(const QString &value);
    static QString powerShellQuote(const QString &value);
    static QString macAppBundlePathFromAppDir(const QString &appDirPath);
    static bool isMacAppTranslocated(const QString &bundlePath);
    static bool canWriteAppBundleLocation(const QString &bundlePath);
    static QString buildMacInstallScript(
        qint64 pid,
        const QString &packagePath,
        const QString &targetAppPath,
        const QString &stagingDir
    );
    static QString buildWindowsInstallScript(
        qint64 pid,
        const QString &zipPath,
        const QString &installDir,
        const QString &exeName,
        const QString &stagingDir
    );
    static QString buildLinuxInstallScript(
        qint64 pid,
        const QString &packagePath,
        const QString &targetAppImagePath,
        const QString &stagingDir
    );

signals:
    void downloadProgress(qint64 bytesReceived, qint64 bytesTotal);
    void statusChanged(const QString &status);
    void readyToInstall(const QString &filePath);
    void failed(const QString &errorMessage);
    void cancelled();

private:
    enum class Stage
    {
        Idle,
        DownloadingChecksums,
        DownloadingPackage,
        VerifyingChecksum
    };

    struct VerificationResult
    {
        bool ok = false;
        QString errorMessage;
    };

    void resetActiveOperations(bool removeTempDir);
    void failAndCleanup(const QString &message);
    void startChecksumsDownload(const ReleaseAsset &checksumsAsset);
    void startPackageDownload();
    void startVerification();
    void handleChecksumsFinished();
    void handlePackageReadyRead();
    void handlePackageFinished();
    void handleVerificationFinished();

    QNetworkAccessManager *networkManager;
    QNetworkReply *activeReply = nullptr;
    QFutureWatcher<VerificationResult> *verificationWatcher = nullptr;
    std::unique_ptr<QTemporaryDir> workingDir;
    std::unique_ptr<QFile> outputFile;

    Stage currentStage = Stage::Idle;
    quint64 generation = 0;
    bool installerLaunched = false;

    std::optional<ReleaseAsset> targetAsset;
    QString expectedSha256;
    QString packageFilePath;
};

#endif // APPUPDATER_H
