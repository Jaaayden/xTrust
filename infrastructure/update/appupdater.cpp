#include "infrastructure/update/appupdater.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

namespace
{
bool isIgnoredAuxiliaryAsset(const QString &lowerName)
{
    return lowerName == QStringLiteral("sha256sums.txt")
        || lowerName.endsWith(QStringLiteral(".sha256"))
        || lowerName.endsWith(QStringLiteral(".sha256sum"))
        || lowerName.endsWith(QStringLiteral(".sig"))
        || lowerName.endsWith(QStringLiteral(".asc"))
        || lowerName.endsWith(QStringLiteral(".blockmap"));
}

bool containsToken(const QString &lowerName, const QString &token)
{
    const QRegularExpression pattern(
        QStringLiteral("(?:^|[^a-z0-9])%1(?:[^a-z0-9]|$)")
            .arg(QRegularExpression::escape(token))
    );
    return pattern.match(lowerName).hasMatch();
}

bool matchesPlatform(const QString &lowerName, AppUpdater::Platform platform)
{
    switch (platform)
    {
    case AppUpdater::Platform::MacOS:
        return containsToken(lowerName, QStringLiteral("macos"))
            || containsToken(lowerName, QStringLiteral("darwin"))
            || containsToken(lowerName, QStringLiteral("osx"));
    case AppUpdater::Platform::Windows:
        return containsToken(lowerName, QStringLiteral("windows"))
            || containsToken(lowerName, QStringLiteral("win64"))
            || containsToken(lowerName, QStringLiteral("win32"))
            || containsToken(lowerName, QStringLiteral("win"));
    case AppUpdater::Platform::Linux:
        return containsToken(lowerName, QStringLiteral("linux"));
    case AppUpdater::Platform::Unsupported:
        return false;
    }
    return false;
}

bool matchesArch(const QString &lowerName, AppUpdater::Arch arch)
{
    switch (arch)
    {
    case AppUpdater::Arch::Arm64:
        return containsToken(lowerName, QStringLiteral("arm64"))
            || containsToken(lowerName, QStringLiteral("aarch64"));
    case AppUpdater::Arch::X64:
        return containsToken(lowerName, QStringLiteral("x64"))
            || containsToken(lowerName, QStringLiteral("x86_64"))
            || containsToken(lowerName, QStringLiteral("amd64"))
            || containsToken(lowerName, QStringLiteral("win64"));
    case AppUpdater::Arch::Unknown:
        return false;
    }
    return false;
}

int extensionPriority(const QString &lowerName, AppUpdater::Platform platform)
{
    switch (platform)
    {
    case AppUpdater::Platform::MacOS:
        if (lowerName.endsWith(QStringLiteral(".dmg")))
        {
            return 0;
        }
        if (lowerName.endsWith(QStringLiteral(".tar"))
            || lowerName.endsWith(QStringLiteral(".tar.gz"))
            || lowerName.endsWith(QStringLiteral(".tgz")))
        {
            return 1;
        }
        if (lowerName.endsWith(QStringLiteral(".zip")))
        {
            return 2;
        }
        return -1;
    case AppUpdater::Platform::Windows:
        return lowerName.endsWith(QStringLiteral(".zip")) ? 0 : -1;
    case AppUpdater::Platform::Linux:
        return lowerName.endsWith(QStringLiteral(".appimage")) ? 0 : -1;
    case AppUpdater::Platform::Unsupported:
        return -1;
    }
    return -1;
}

bool isValidHttpUrl(const QString &urlString)
{
    const QUrl url(urlString);
    return url.isValid()
        && (url.scheme() == QStringLiteral("https")
            || url.scheme() == QStringLiteral("http"));
}

bool isHexSha256(const QString &text)
{
    static const QRegularExpression sha256Pattern(
        QStringLiteral("^[0-9a-fA-F]{64}$")
    );
    return sha256Pattern.match(text).hasMatch();
}

QNetworkRequest createDownloadRequest(const QString &urlString)
{
    QNetworkRequest request{QUrl(urlString)};
    request.setAttribute(
        QNetworkRequest::RedirectPolicyAttribute,
        QNetworkRequest::NoLessSafeRedirectPolicy
    );
    request.setTransferTimeout(30000);
    const QString version = QCoreApplication::applicationVersion().isEmpty()
        ? QStringLiteral("dev")
        : QCoreApplication::applicationVersion();
    request.setHeader(
        QNetworkRequest::UserAgentHeader,
        QStringLiteral("xTrust/%1").arg(version)
    );
    return request;
}

bool canWriteDirectory(const QString &dirPath)
{
    const QFileInfo dirInfo(dirPath);
    if (!dirInfo.exists() || !dirInfo.isDir() || !dirInfo.isWritable())
    {
        return false;
    }

    QFile probe(
        QDir(dirPath).filePath(
            QStringLiteral(".xtrust-update-write-test-%1")
                .arg(QCoreApplication::applicationPid())
        )
    );
    if (!probe.open(QIODevice::WriteOnly | QIODevice::NewOnly))
    {
        return false;
    }
    probe.close();
    probe.remove();
    return true;
}

bool writeTextFile(
    const QString &path,
    const QByteArray &bytes,
    QFileDevice::Permissions permissions,
    QString *errorMessage
)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法写入安装脚本：%1").arg(file.errorString());
        }
        return false;
    }
    if (file.write(bytes) != bytes.size() || !file.flush())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("写入安装脚本失败：%1").arg(file.errorString());
        }
        file.close();
        return false;
    }
    file.close();
    if (!file.setPermissions(permissions))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法设置安装脚本执行权限");
        }
        return false;
    }
    return true;
}
}

AppUpdater::AppUpdater(QObject *parent)
    : QObject(parent),
      networkManager(new QNetworkAccessManager(this))
{
}

AppUpdater::~AppUpdater()
{
    resetActiveOperations(!installerLaunched);
}

void AppUpdater::startDownload(const ReleaseInfo &release)
{
    if (isBusy())
    {
        return;
    }

    resetActiveOperations(true);
    installerLaunched = false;
    ++generation;

    const std::optional<ReleaseAsset> asset = selectReleaseAsset(release);
    if (!asset.has_value())
    {
        emit failed(
            QStringLiteral("未找到适用于当前系统架构的安装包，请前往浏览器下载页手动更新。")
        );
        return;
    }

    const std::optional<ReleaseAsset> checksumsAsset = findChecksumsAsset(release);
    if (!checksumsAsset.has_value())
    {
        emit failed(
            QStringLiteral("该版本缺少 SHA256SUMS.txt 校验文件，为确保安全请通过浏览器下载。")
        );
        return;
    }

    workingDir = std::make_unique<QTemporaryDir>();
    if (!workingDir->isValid())
    {
        workingDir.reset();
        emit failed(QStringLiteral("无法创建临时下载目录。"));
        return;
    }

    targetAsset = asset;
    const QString safeName = QFileInfo(asset->name).fileName();
    packageFilePath = workingDir->filePath(safeName);

    startChecksumsDownload(*checksumsAsset);
}

void AppUpdater::cancel()
{
    if (!isBusy())
    {
        return;
    }

    ++generation;
    resetActiveOperations(true);
    emit statusChanged(QStringLiteral("已取消更新"));
    emit cancelled();
}

bool AppUpdater::launchInstallerAndExit(
    const QString &packagePath,
    QString *errorMessage
)
{
    auto setError = [errorMessage](const QString &msg)
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = msg;
        }
    };

    const QFileInfo pkgInfo(packagePath);
    if (packagePath.isEmpty() || !pkgInfo.exists() || !pkgInfo.isFile())
    {
        setError(QStringLiteral("更新包文件不存在，请重新下载。"));
        return false;
    }

    const qint64 pid = QCoreApplication::applicationPid();
    const QString absolutePkgPath = pkgInfo.absoluteFilePath();

#if defined(Q_OS_MACOS)
    const QString bundlePath =
        macAppBundlePathFromAppDir(QCoreApplication::applicationDirPath());
    if (bundlePath.isEmpty())
    {
        setError(
            QStringLiteral("当前未在 .app 应用包中运行，无法自动替换安装，请通过浏览器手动下载。")
        );
        return false;
    }
    if (isMacAppTranslocated(bundlePath))
    {
        setError(
            QStringLiteral("应用当前处于 macOS 安全隔离（AppTranslocation）路径中，请先将应用移至「应用程序」文件夹后重试，或手动下载更新。")
        );
        return false;
    }
    if (!canWriteAppBundleLocation(bundlePath))
    {
        setError(
            QStringLiteral("当前应用所在目录只读或权限不足，无法自动覆盖安装，请先移至可写目录（如「应用程序」）或手动下载更新。")
        );
        return false;
    }

    QTemporaryDir stagingTempDir;
    stagingTempDir.setAutoRemove(false);
    if (!stagingTempDir.isValid())
    {
        setError(QStringLiteral("无法创建安装临时目录。"));
        return false;
    }
    const QString stagingDir = stagingTempDir.path();
    const QString scriptPath = QDir(stagingDir).filePath(QStringLiteral("install_update.sh"));
    const QString script = buildMacInstallScript(pid, absolutePkgPath, bundlePath, stagingDir);

    QString writeError;
    if (!writeTextFile(
            scriptPath,
            script.toUtf8(),
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner,
            &writeError))
    {
        QDir(stagingDir).removeRecursively();
        setError(writeError);
        return false;
    }

    if (!QProcess::startDetached(QStringLiteral("/bin/sh"), {scriptPath}))
    {
        QDir(stagingDir).removeRecursively();
        setError(QStringLiteral("无法启动自动安装脚本，请尝试通过浏览器手动更新。"));
        return false;
    }
#elif defined(Q_OS_WIN)
    const QString installDir = QCoreApplication::applicationDirPath();
    const QString exeName = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
    if (!canWriteDirectory(installDir))
    {
        setError(
            QStringLiteral("当前安装目录无写入权限，请以管理员身份运行或通过浏览器下载安装包手动更新。")
        );
        return false;
    }

    QTemporaryDir stagingTempDir;
    stagingTempDir.setAutoRemove(false);
    if (!stagingTempDir.isValid())
    {
        setError(QStringLiteral("无法创建安装临时目录。"));
        return false;
    }
    const QString stagingDir = stagingTempDir.path();
    const QString scriptPath = QDir(stagingDir).filePath(QStringLiteral("install_update.ps1"));
    const QString script =
        buildWindowsInstallScript(pid, absolutePkgPath, installDir, exeName, stagingDir);

    QByteArray utf8WithBom("\xEF\xBB\xBF", 3);
    utf8WithBom.append(script.toUtf8());

    QString writeError;
    if (!writeTextFile(
            scriptPath,
            utf8WithBom,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner,
            &writeError))
    {
        QDir(stagingDir).removeRecursively();
        setError(writeError);
        return false;
    }

    if (!QProcess::startDetached(
            QStringLiteral("powershell.exe"),
            {
                QStringLiteral("-NoProfile"),
                QStringLiteral("-ExecutionPolicy"),
                QStringLiteral("Bypass"),
                QStringLiteral("-WindowStyle"),
                QStringLiteral("Hidden"),
                QStringLiteral("-File"),
                scriptPath
            }))
    {
        QDir(stagingDir).removeRecursively();
        setError(QStringLiteral("无法启动 PowerShell 自动安装脚本，请尝试手动解压覆盖安装。"));
        return false;
    }
#elif defined(Q_OS_LINUX)
    const QString appImagePath = qEnvironmentVariable("APPIMAGE");
    const QFileInfo appImageInfo(appImagePath);
    if (appImagePath.isEmpty()
        || !appImageInfo.exists()
        || !appImageInfo.isFile()
        || !canWriteDirectory(appImageInfo.absolutePath())
        || !appImageInfo.isWritable())
    {
        setError(
            QStringLiteral("当前未通过可写 AppImage 运行，无法自动替换更新，请通过浏览器下载最新版本。")
        );
        return false;
    }

    QTemporaryDir stagingTempDir;
    stagingTempDir.setAutoRemove(false);
    if (!stagingTempDir.isValid())
    {
        setError(QStringLiteral("无法创建安装临时目录。"));
        return false;
    }
    const QString stagingDir = stagingTempDir.path();
    const QString scriptPath = QDir(stagingDir).filePath(QStringLiteral("install_update.sh"));
    const QString script = buildLinuxInstallScript(
        pid,
        absolutePkgPath,
        appImageInfo.absoluteFilePath(),
        stagingDir
    );

    QString writeError;
    if (!writeTextFile(
            scriptPath,
            script.toUtf8(),
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner,
            &writeError))
    {
        QDir(stagingDir).removeRecursively();
        setError(writeError);
        return false;
    }

    if (!QProcess::startDetached(QStringLiteral("/bin/sh"), {scriptPath}))
    {
        QDir(stagingDir).removeRecursively();
        setError(QStringLiteral("无法启动自动安装脚本，请尝试手动替换 AppImage。"));
        return false;
    }
#else
    setError(QStringLiteral("当前平台不支持自动安装，请通过浏览器手动下载更新。"));
    return false;
#endif

    installerLaunched = true;
    if (workingDir)
    {
        workingDir->setAutoRemove(false);
    }
    return true;
}

bool AppUpdater::isBusy() const
{
    return currentStage != Stage::Idle;
}

QString AppUpdater::downloadedFilePath() const
{
    return packageFilePath;
}

std::optional<ReleaseAsset> AppUpdater::selectedAsset() const
{
    return targetAsset;
}

AppUpdater::Platform AppUpdater::currentPlatform()
{
#if defined(Q_OS_MACOS)
    return Platform::MacOS;
#elif defined(Q_OS_WIN)
    return Platform::Windows;
#elif defined(Q_OS_LINUX)
    return Platform::Linux;
#else
    return Platform::Unsupported;
#endif
}

AppUpdater::Arch AppUpdater::currentArch()
{
    const QString arch = QSysInfo::currentCpuArchitecture().toLower();
    if (arch == QStringLiteral("arm64") || arch == QStringLiteral("aarch64"))
    {
        return Arch::Arm64;
    }
    if (arch == QStringLiteral("x86_64")
        || arch == QStringLiteral("amd64")
        || arch == QStringLiteral("x64"))
    {
        return Arch::X64;
    }
    return Arch::Unknown;
}

std::optional<ReleaseAsset> AppUpdater::selectReleaseAsset(
    const ReleaseInfo &release,
    Platform platform,
    Arch arch
)
{
    if (platform == Platform::Unsupported || arch == Arch::Unknown)
    {
        return std::nullopt;
    }

    std::optional<ReleaseAsset> bestAsset;
    int bestPriority = 1000;

    for (const ReleaseAsset &asset : release.assets)
    {
        if (asset.name.isEmpty() || !isValidHttpUrl(asset.downloadUrl))
        {
            continue;
        }

        const QString lowerName = asset.name.toLower();
        if (isIgnoredAuxiliaryAsset(lowerName))
        {
            continue;
        }
        if (!matchesPlatform(lowerName, platform) || !matchesArch(lowerName, arch))
        {
            continue;
        }

        const int priority = extensionPriority(lowerName, platform);
        if (priority < 0)
        {
            continue;
        }

        if (!bestAsset.has_value() || priority < bestPriority)
        {
            bestAsset = asset;
            bestPriority = priority;
        }
    }

    return bestAsset;
}

std::optional<ReleaseAsset> AppUpdater::findChecksumsAsset(const ReleaseInfo &release)
{
    for (const ReleaseAsset &asset : release.assets)
    {
        if (asset.name.compare(QStringLiteral("SHA256SUMS.txt"), Qt::CaseInsensitive) == 0
            && isValidHttpUrl(asset.downloadUrl))
        {
            return asset;
        }
    }
    return std::nullopt;
}

QMap<QString, QString> AppUpdater::parseSha256Sums(const QByteArray &content)
{
    QMap<QString, QString> sums;
    const QString text = QString::fromUtf8(content);
    const QStringList lines = text.split('\n');

    static const QRegularExpression linePattern(
        QStringLiteral("^([0-9a-fA-F]{64})\\s+\\*?(.+)$")
    );

    for (const QString &rawLine : lines)
    {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith('#'))
        {
            continue;
        }

        const QRegularExpressionMatch match = linePattern.match(line);
        if (!match.hasMatch())
        {
            continue;
        }

        const QString digest = match.captured(1).toLower();
        QString fileName = match.captured(2).trimmed();
        if (fileName.startsWith(QStringLiteral("./")))
        {
            fileName.remove(0, 2);
        }
        if (fileName.isEmpty())
        {
            continue;
        }

        sums.insert(fileName, digest);
        const QString baseName = QFileInfo(fileName).fileName();
        if (!baseName.isEmpty() && !sums.contains(baseName))
        {
            sums.insert(baseName, digest);
        }
    }

    return sums;
}

std::optional<QString> AppUpdater::sha256ForFile(
    const QString &filePath,
    QString *errorMessage
)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法读取文件进行校验：%1").arg(file.errorString());
        }
        return std::nullopt;
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buffer;
    buffer.resize(65536);

    while (!file.atEnd())
    {
        const qint64 bytesRead = file.read(buffer.data(), buffer.size());
        if (bytesRead < 0)
        {
            if (errorMessage != nullptr)
            {
                *errorMessage = QStringLiteral("读取文件失败：%1").arg(file.errorString());
            }
            return std::nullopt;
        }
        if (bytesRead > 0)
        {
            hash.addData(QByteArrayView(buffer.constData(), bytesRead));
        }
    }

    return QString::fromLatin1(hash.result().toHex()).toLower();
}

bool AppUpdater::verifySha256(
    const QString &filePath,
    const QString &expectedHexDigest,
    QString *errorMessage
)
{
    const QString normalizedExpected = expectedHexDigest.trimmed().toLower();
    if (!isHexSha256(normalizedExpected))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无效的 SHA256 校验值格式");
        }
        return false;
    }

    const std::optional<QString> actual = sha256ForFile(filePath, errorMessage);
    if (!actual.has_value())
    {
        return false;
    }

    if (*actual != normalizedExpected)
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral(
                "安装包 SHA256 校验不匹配（预期 %1，实际 %2），文件可能已损坏或被篡改。"
            ).arg(normalizedExpected.left(12), actual->left(12));
        }
        return false;
    }

    return true;
}

QString AppUpdater::shellQuote(const QString &value)
{
    QString escaped = value;
    escaped.replace(QStringLiteral("'"), QStringLiteral("'\"'\"'"));
    return QStringLiteral("'%1'").arg(escaped);
}

QString AppUpdater::powerShellQuote(const QString &value)
{
    QString escaped = value;
    escaped.replace(QStringLiteral("'"), QStringLiteral("''"));
    return QStringLiteral("'%1'").arg(escaped);
}

QString AppUpdater::macAppBundlePathFromAppDir(const QString &appDirPath)
{
    const QFileInfo macOsInfo(QDir::cleanPath(appDirPath));
    if (macOsInfo.fileName() != QStringLiteral("MacOS"))
    {
        return {};
    }
    const QFileInfo contentsInfo(macOsInfo.path());
    if (contentsInfo.fileName() != QStringLiteral("Contents"))
    {
        return {};
    }
    const QFileInfo bundleInfo(contentsInfo.path());
    if (!bundleInfo.fileName().endsWith(QStringLiteral(".app"), Qt::CaseInsensitive))
    {
        return {};
    }
    return bundleInfo.absoluteFilePath();
}

bool AppUpdater::isMacAppTranslocated(const QString &bundlePath)
{
    return bundlePath.contains(QStringLiteral("/AppTranslocation/"));
}

bool AppUpdater::canWriteAppBundleLocation(const QString &bundlePath)
{
    if (bundlePath.isEmpty())
    {
        return false;
    }
    const QFileInfo bundleInfo(bundlePath);
    if (!bundleInfo.exists() || !bundleInfo.isDir())
    {
        return false;
    }
    if (!canWriteDirectory(bundleInfo.absolutePath()))
    {
        return false;
    }
    return bundleInfo.isWritable();
}

QString AppUpdater::buildMacInstallScript(
    qint64 pid,
    const QString &packagePath,
    const QString &targetAppPath,
    const QString &stagingDir
)
{
    const QString lowerPkg = packagePath.toLower();
    QString extractSnippet;
    if (lowerPkg.endsWith(QStringLiteral(".dmg")))
    {
        extractSnippet = QStringLiteral(
            "MOUNT_POINT=\"$WORK_DIR/mnt\"\n"
            "mkdir -p \"$MOUNT_POINT\"\n"
            "cleanup_mount() {\n"
            "    hdiutil detach \"$MOUNT_POINT\" -quiet 2>/dev/null || "
            "hdiutil detach \"$MOUNT_POINT\" -force -quiet 2>/dev/null || true\n"
            "}\n"
            "trap cleanup_mount EXIT INT TERM\n"
            "hdiutil attach -nobrowse -readonly -quiet -mountpoint \"$MOUNT_POINT\" \"$PKG\" || exit 1\n"
            "SRC_APP=$(find \"$MOUNT_POINT\" -maxdepth 2 -type d -name '*.app' -print -quit)\n"
            "[ -n \"$SRC_APP\" ] || exit 1\n"
            "rm -rf \"$NEW_APP\"\n"
            "ditto \"$SRC_APP\" \"$NEW_APP\" || exit 1\n"
            "cleanup_mount\n"
            "trap - EXIT INT TERM\n"
        );
    }
    else if (lowerPkg.endsWith(QStringLiteral(".tar"))
             || lowerPkg.endsWith(QStringLiteral(".tar.gz"))
             || lowerPkg.endsWith(QStringLiteral(".tgz")))
    {
        extractSnippet = QStringLiteral(
            "EXTRACT_DIR=\"$WORK_DIR/extracted\"\n"
            "mkdir -p \"$EXTRACT_DIR\"\n"
            "tar -xf \"$PKG\" -C \"$EXTRACT_DIR\" || exit 1\n"
            "SRC_APP=$(find \"$EXTRACT_DIR\" -maxdepth 2 -type d -name '*.app' -print -quit)\n"
            "[ -n \"$SRC_APP\" ] || exit 1\n"
            "rm -rf \"$NEW_APP\"\n"
            "mv \"$SRC_APP\" \"$NEW_APP\" || exit 1\n"
        );
    }
    else
    {
        extractSnippet = QStringLiteral(
            "EXTRACT_DIR=\"$WORK_DIR/extracted\"\n"
            "mkdir -p \"$EXTRACT_DIR\"\n"
            "ditto -xk \"$PKG\" \"$EXTRACT_DIR\" || exit 1\n"
            "SRC_APP=$(find \"$EXTRACT_DIR\" -maxdepth 2 -type d -name '*.app' -print -quit)\n"
            "[ -n \"$SRC_APP\" ] || exit 1\n"
            "rm -rf \"$NEW_APP\"\n"
            "mv \"$SRC_APP\" \"$NEW_APP\" || exit 1\n"
        );
    }

    return QStringLiteral(
        "#!/bin/sh\n"
        "set -u\n"
        "PID=%1\n"
        "PKG=%2\n"
        "TARGET_APP=%3\n"
        "WORK_DIR=%4\n"
        "NEW_APP=\"$WORK_DIR/new.app\"\n"
        "BACKUP_APP=\"$WORK_DIR/backup.app\"\n"
        "\n"
        "i=0\n"
        "while kill -0 \"$PID\" 2>/dev/null; do\n"
        "    if [ \"$i\" -ge 120 ]; then\n"
        "        exit 1\n"
        "    fi\n"
        "    sleep 0.5\n"
        "    i=$((i + 1))\n"
        "done\n"
        "\n"
        "%5"
        "rm -rf \"$BACKUP_APP\"\n"
        "if [ -e \"$TARGET_APP\" ]; then\n"
        "    mv \"$TARGET_APP\" \"$BACKUP_APP\" || exit 1\n"
        "fi\n"
        "if ! mv \"$NEW_APP\" \"$TARGET_APP\"; then\n"
        "    rm -rf \"$TARGET_APP\"\n"
        "    if [ -e \"$BACKUP_APP\" ]; then\n"
        "        mv \"$BACKUP_APP\" \"$TARGET_APP\" || true\n"
        "    fi\n"
        "    exit 1\n"
        "fi\n"
        "rm -rf \"$BACKUP_APP\"\n"
        "xattr -dr com.apple.quarantine \"$TARGET_APP\" 2>/dev/null || true\n"
        "PKG_DIR=$(dirname \"$PKG\")\n"
        "rm -f \"$PKG\"\n"
        "rmdir \"$PKG_DIR\" 2>/dev/null || true\n"
        "rm -rf \"$WORK_DIR\"\n"
        "open -n \"$TARGET_APP\"\n"
    ).arg(
        QString::number(pid),
        shellQuote(packagePath),
        shellQuote(targetAppPath),
        shellQuote(stagingDir),
        extractSnippet
    );
}

QString AppUpdater::buildWindowsInstallScript(
    qint64 pid,
    const QString &zipPath,
    const QString &installDir,
    const QString &exeName,
    const QString &stagingDir
)
{
    return QStringLiteral(
        "$ErrorActionPreference = 'Stop'\n"
        "$targetPid = %1\n"
        "$zipPath = %2\n"
        "$installDir = %3\n"
        "$exeName = %4\n"
        "$stagingDir = %5\n"
        "\n"
        "for ($i = 0; $i -lt 120; $i++) {\n"
        "    if (-not (Get-Process -Id $targetPid -ErrorAction SilentlyContinue)) {\n"
        "        break\n"
        "    }\n"
        "    Start-Sleep -Milliseconds 500\n"
        "}\n"
        "if (Get-Process -Id $targetPid -ErrorAction SilentlyContinue) {\n"
        "    exit 1\n"
        "}\n"
        "\n"
        "$extractDir = Join-Path $stagingDir 'extracted'\n"
        "New-Item -ItemType Directory -Path $extractDir -Force | Out-Null\n"
        "Expand-Archive -Path $zipPath -DestinationPath $extractDir -Force\n"
        "$exeFile = Get-ChildItem -Path $extractDir -Filter $exeName -File -Recurse | Select-Object -First 1\n"
        "if (-not $exeFile) {\n"
        "    exit 1\n"
        "}\n"
        "$sourceDir = $exeFile.DirectoryName\n"
        "Copy-Item -Path (Join-Path $sourceDir '*') -Destination $installDir -Recurse -Force\n"
        "$targetExe = Join-Path $installDir $exeName\n"
        "$pkgDir = Split-Path -Path $zipPath -Parent\n"
        "Remove-Item -Path $zipPath -Force -ErrorAction SilentlyContinue\n"
        "if ($pkgDir -and (Test-Path $pkgDir) -and -not (Get-ChildItem -Path $pkgDir -Force)) {\n"
        "    Remove-Item -Path $pkgDir -Force -ErrorAction SilentlyContinue\n"
        "}\n"
        "Remove-Item -Path $stagingDir -Recurse -Force -ErrorAction SilentlyContinue\n"
        "Start-Process -FilePath $targetExe -WorkingDirectory $installDir\n"
    ).arg(
        QString::number(pid),
        powerShellQuote(zipPath),
        powerShellQuote(installDir),
        powerShellQuote(exeName),
        powerShellQuote(stagingDir)
    );
}

QString AppUpdater::buildLinuxInstallScript(
    qint64 pid,
    const QString &packagePath,
    const QString &targetAppImagePath,
    const QString &stagingDir
)
{
    return QStringLiteral(
        "#!/bin/sh\n"
        "set -u\n"
        "PID=%1\n"
        "PKG=%2\n"
        "TARGET_APPIMAGE=%3\n"
        "WORK_DIR=%4\n"
        "BACKUP_APP=\"$WORK_DIR/backup.AppImage\"\n"
        "\n"
        "i=0\n"
        "while kill -0 \"$PID\" 2>/dev/null; do\n"
        "    if [ \"$i\" -ge 120 ]; then\n"
        "        exit 1\n"
        "    fi\n"
        "    sleep 0.5\n"
        "    i=$((i + 1))\n"
        "done\n"
        "\n"
        "chmod +x \"$PKG\" || exit 1\n"
        "if [ -e \"$TARGET_APPIMAGE\" ]; then\n"
        "    cp -p \"$TARGET_APPIMAGE\" \"$BACKUP_APP\" 2>/dev/null || true\n"
        "fi\n"
        "if ! mv -f \"$PKG\" \"$TARGET_APPIMAGE\"; then\n"
        "    if [ -e \"$BACKUP_APP\" ] && [ ! -e \"$TARGET_APPIMAGE\" ]; then\n"
        "        mv -f \"$BACKUP_APP\" \"$TARGET_APPIMAGE\" || true\n"
        "    fi\n"
        "    exit 1\n"
        "fi\n"
        "chmod +x \"$TARGET_APPIMAGE\" || true\n"
        "PKG_DIR=$(dirname \"$PKG\")\n"
        "rmdir \"$PKG_DIR\" 2>/dev/null || true\n"
        "rm -rf \"$WORK_DIR\"\n"
        "nohup \"$TARGET_APPIMAGE\" >/dev/null 2>&1 &\n"
    ).arg(
        QString::number(pid),
        shellQuote(packagePath),
        shellQuote(targetAppImagePath),
        shellQuote(stagingDir)
    );
}

void AppUpdater::resetActiveOperations(bool removeTempDir)
{
    if (activeReply != nullptr)
    {
        QNetworkReply *reply = activeReply;
        activeReply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }

    if (verificationWatcher != nullptr)
    {
        QFutureWatcher<VerificationResult> *watcher = verificationWatcher;
        verificationWatcher = nullptr;
        watcher->disconnect(this);
        watcher->cancel();
        watcher->waitForFinished();
        watcher->deleteLater();
    }

    if (outputFile)
    {
        if (outputFile->isOpen())
        {
            outputFile->close();
        }
        outputFile.reset();
    }

    if (removeTempDir && workingDir)
    {
        workingDir->remove();
        workingDir.reset();
    }

    currentStage = Stage::Idle;
}

void AppUpdater::failAndCleanup(const QString &message)
{
    resetActiveOperations(true);
    packageFilePath.clear();
    emit statusChanged(QStringLiteral("更新失败"));
    emit failed(message);
}

void AppUpdater::startChecksumsDownload(const ReleaseAsset &checksumsAsset)
{
    currentStage = Stage::DownloadingChecksums;
    emit statusChanged(QStringLiteral("正在获取校验信息..."));

    const quint64 requestGeneration = generation;
    activeReply = networkManager->get(createDownloadRequest(checksumsAsset.downloadUrl));
    connect(activeReply, &QNetworkReply::finished, this,
            [this, requestGeneration]()
            {
                if (requestGeneration != generation)
                {
                    return;
                }
                handleChecksumsFinished();
            });
}

void AppUpdater::handleChecksumsFinished()
{
    if (activeReply == nullptr)
    {
        return;
    }

    QNetworkReply *reply = activeReply;
    activeReply = nullptr;

    const int statusCode =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorString = reply->errorString();
    const QByteArray payload = reply->readAll();
    reply->deleteLater();

    if (error != QNetworkReply::NoError || statusCode < 200 || statusCode >= 300)
    {
        failAndCleanup(
            QStringLiteral("下载 SHA256SUMS.txt 失败：%1").arg(errorString)
        );
        return;
    }

    const QMap<QString, QString> sums = parseSha256Sums(payload);
    const QString targetName = targetAsset.has_value() ? targetAsset->name : QString();
    const QString baseName = QFileInfo(targetName).fileName();
    QString foundDigest = sums.value(targetName);
    if (foundDigest.isEmpty())
    {
        foundDigest = sums.value(baseName);
    }

    if (foundDigest.isEmpty())
    {
        failAndCleanup(
            QStringLiteral("SHA256SUMS.txt 中未包含安装包 %1 的校验值，请通过浏览器下载。")
                .arg(targetName)
        );
        return;
    }

    expectedSha256 = foundDigest;
    startPackageDownload();
}

void AppUpdater::startPackageDownload()
{
    if (!targetAsset.has_value())
    {
        failAndCleanup(QStringLiteral("未选择安装包。"));
        return;
    }

    outputFile = std::make_unique<QFile>(packageFilePath);
    if (!outputFile->open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        failAndCleanup(
            QStringLiteral("无法创建本地下载文件：%1").arg(outputFile->errorString())
        );
        return;
    }

    currentStage = Stage::DownloadingPackage;
    emit statusChanged(QStringLiteral("正在下载 %1...").arg(targetAsset->name));
    emit downloadProgress(0, targetAsset->size);

    const quint64 requestGeneration = generation;
    const qint64 fallbackSize = targetAsset->size;
    activeReply = networkManager->get(createDownloadRequest(targetAsset->downloadUrl));

    connect(activeReply, &QNetworkReply::readyRead, this,
            [this, requestGeneration]()
            {
                if (requestGeneration != generation)
                {
                    return;
                }
                handlePackageReadyRead();
            });

    connect(activeReply, &QNetworkReply::downloadProgress, this,
            [this, requestGeneration, fallbackSize](qint64 received, qint64 total)
            {
                if (requestGeneration != generation)
                {
                    return;
                }
                emit downloadProgress(received, total > 0 ? total : fallbackSize);
            });

    connect(activeReply, &QNetworkReply::finished, this,
            [this, requestGeneration]()
            {
                if (requestGeneration != generation)
                {
                    return;
                }
                handlePackageFinished();
            });
}

void AppUpdater::handlePackageReadyRead()
{
    if (activeReply == nullptr || !outputFile)
    {
        return;
    }

    while (activeReply->bytesAvailable() > 0)
    {
        const QByteArray chunk = activeReply->read(65536);
        if (chunk.isEmpty())
        {
            break;
        }
        if (outputFile->write(chunk) != chunk.size())
        {
            const QString writeError = outputFile->errorString();
            failAndCleanup(
                QStringLiteral("写入下载文件失败：%1").arg(writeError)
            );
            return;
        }
    }
}

void AppUpdater::handlePackageFinished()
{
    if (activeReply == nullptr)
    {
        return;
    }

    handlePackageReadyRead();
    if (activeReply == nullptr)
    {
        return;
    }

    QNetworkReply *reply = activeReply;
    activeReply = nullptr;

    const int statusCode =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorString = reply->errorString();
    reply->deleteLater();

    if (outputFile)
    {
        if (!outputFile->flush())
        {
            const QString flushError = outputFile->errorString();
            failAndCleanup(QStringLiteral("保存下载文件失败：%1").arg(flushError));
            return;
        }
        outputFile->close();
        outputFile.reset();
    }

    if (error != QNetworkReply::NoError || statusCode < 200 || statusCode >= 300)
    {
        failAndCleanup(
            QStringLiteral("下载安装包失败：%1").arg(errorString)
        );
        return;
    }

    startVerification();
}

void AppUpdater::startVerification()
{
    currentStage = Stage::VerifyingChecksum;
    emit statusChanged(QStringLiteral("正在校验文件完整性 (SHA256)..."));

    const quint64 requestGeneration = generation;
    const QString filePath = packageFilePath;
    const QString digest = expectedSha256;

    verificationWatcher = new QFutureWatcher<VerificationResult>(this);
    connect(verificationWatcher, &QFutureWatcher<VerificationResult>::finished, this,
            [this, requestGeneration]()
            {
                if (requestGeneration != generation)
                {
                    return;
                }
                handleVerificationFinished();
            });

    verificationWatcher->setFuture(
        QtConcurrent::run([filePath, digest]() -> VerificationResult
        {
            VerificationResult result;
            result.ok = verifySha256(filePath, digest, &result.errorMessage);
            return result;
        })
    );
}

void AppUpdater::handleVerificationFinished()
{
    if (verificationWatcher == nullptr)
    {
        return;
    }

    const VerificationResult result = verificationWatcher->result();
    verificationWatcher->deleteLater();
    verificationWatcher = nullptr;
    currentStage = Stage::Idle;

    if (!result.ok)
    {
        failAndCleanup(
            result.errorMessage.isEmpty()
                ? QStringLiteral("SHA256 校验失败")
                : result.errorMessage
        );
        return;
    }

    emit statusChanged(QStringLiteral("校验通过，准备安装..."));
    emit readyToInstall(packageFilePath);
}
