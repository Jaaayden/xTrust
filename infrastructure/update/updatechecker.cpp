#include "infrastructure/update/updatechecker.h"

#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStringView>
#include <QTimer>
#include <QVersionNumber>

#include <stdexcept>

#include "application/applicationconstants.h"
#include "infrastructure/coreprocess/coreexecutable.h"

namespace
{
enum class VersionSuffixKind
{
    Prerelease,
    Stable,
    Hotfix
};

QString normalizedSuffix(const QString &version, qsizetype suffixIndex)
{
    QString suffix = version.mid(suffixIndex);
    while (!suffix.isEmpty() && QStringLiteral("-+_.").contains(suffix.front()))
    {
        suffix.removeFirst();
    }
    return suffix;
}

VersionSuffixKind suffixKind(const QString &suffix)
{
    if (suffix.isEmpty())
    {
        return VersionSuffixKind::Stable;
    }
    if (suffix.startsWith(QStringLiteral("hotfix"), Qt::CaseInsensitive))
    {
        return VersionSuffixKind::Hotfix;
    }
    return VersionSuffixKind::Prerelease;
}

int compareSuffixes(const QString &currentSuffix, const QString &latestSuffix)
{
    qsizetype currentIndex = 0;
    qsizetype latestIndex = 0;
    while (currentIndex < currentSuffix.size() &&
           latestIndex < latestSuffix.size())
    {
        const bool currentIsDigit = currentSuffix.at(currentIndex).isDigit();
        const bool latestIsDigit = latestSuffix.at(latestIndex).isDigit();
        if (currentIsDigit && latestIsDigit)
        {
            qsizetype currentEnd = currentIndex;
            qsizetype latestEnd = latestIndex;
            while (currentEnd < currentSuffix.size() &&
                   currentSuffix.at(currentEnd).isDigit())
            {
                ++currentEnd;
            }
            while (latestEnd < latestSuffix.size() &&
                   latestSuffix.at(latestEnd).isDigit())
            {
                ++latestEnd;
            }

            qsizetype currentNumberStart = currentIndex;
            qsizetype latestNumberStart = latestIndex;
            while (currentNumberStart < currentEnd - 1 &&
                   currentSuffix.at(currentNumberStart) == '0')
            {
                ++currentNumberStart;
            }
            while (latestNumberStart < latestEnd - 1 &&
                   latestSuffix.at(latestNumberStart) == '0')
            {
                ++latestNumberStart;
            }

            const qsizetype currentLength = currentEnd - currentNumberStart;
            const qsizetype latestLength = latestEnd - latestNumberStart;
            if (currentLength != latestLength)
            {
                return currentLength < latestLength ? -1 : 1;
            }

            const QStringView currentNumber(currentSuffix);
            const QStringView latestNumber(latestSuffix);
            const int numberComparison =
                currentNumber.mid(currentNumberStart, currentLength).compare(
                    latestNumber.mid(latestNumberStart, latestLength)
                );
            if (numberComparison != 0)
            {
                return numberComparison;
            }

            currentIndex = currentEnd;
            latestIndex = latestEnd;
            continue;
        }

        const QChar currentCharacter = currentSuffix.at(currentIndex).toLower();
        const QChar latestCharacter = latestSuffix.at(latestIndex).toLower();
        if (currentCharacter != latestCharacter)
        {
            return currentCharacter < latestCharacter ? -1 : 1;
        }
        ++currentIndex;
        ++latestIndex;
    }

    if (currentIndex == currentSuffix.size() &&
        latestIndex == latestSuffix.size())
    {
        return 0;
    }
    return currentIndex == currentSuffix.size() ? -1 : 1;
}
}

UpdateChecker::UpdateChecker(QObject *parent)
    : QObject(parent),
      versions{
          QApplication::applicationVersion(),
          QStringLiteral("正在检查"),
          QStringLiteral("未知"),
          QStringLiteral("正在检查")
      },
      uiNetworkManager(new QNetworkAccessManager(this)),
      coreNetworkManager(new QNetworkAccessManager(this)),
      coreVersionTimeoutTimer(new QTimer(this))
{
    coreVersionTimeoutTimer->setSingleShot(true);
    connect(uiNetworkManager, &QNetworkAccessManager::finished,
            this, &UpdateChecker::handleUiReply);
    connect(coreNetworkManager, &QNetworkAccessManager::finished,
            this, &UpdateChecker::handleCoreReply);
    connect(coreVersionTimeoutTimer, &QTimer::timeout, this, [this]()
    {
        if (coreVersionProcess != nullptr && coreVersionProcess->state() != QProcess::NotRunning)
        {
            ++coreVersionGeneration;
            coreVersionProcess->disconnect(this);
            coreVersionProcess->kill();
            coreVersionProcess->waitForFinished(1000);
            qWarning().noquote() << "检查核心版本失败：核心运行超时";
            versions.coreVersion = QStringLiteral("错误");
            coreVersionResolved = false;
            emit versionInfoChanged(versions);
        }
    });
}

UpdateChecker::~UpdateChecker()
{
    if (coreVersionTimeoutTimer != nullptr)
    {
        coreVersionTimeoutTimer->stop();
    }
    if (coreVersionProcess != nullptr)
    {
        coreVersionProcess->disconnect(this);
        if (coreVersionProcess->state() != QProcess::NotRunning)
        {
            coreVersionProcess->kill();
            coreVersionProcess->waitForFinished(1000);
        }
    }
}

const VersionInfo &UpdateChecker::versionInfo() const
{
    return versions;
}

void UpdateChecker::markDisabled()
{
    versions.uiLatest = QStringLiteral("已禁用");
    versions.coreLatest = QStringLiteral("已禁用");
    emit versionInfoChanged(versions);
}

void UpdateChecker::check()
{
    coreVersionResolved = false;
    coreLatestResolved = false;
    coreUpdateLogged = false;
    versions.coreVersion = QStringLiteral("正在检查");
    emit versionInfoChanged(versions);

    startCoreVersionCheck();

    auto createApiRequest = [](const QString &urlString) -> QNetworkRequest
    {
        QNetworkRequest request{QUrl(urlString)};
        request.setTransferTimeout(15000);
        const QString version = QCoreApplication::applicationVersion().isEmpty()
            ? QStringLiteral("dev")
            : QCoreApplication::applicationVersion();
        request.setHeader(
            QNetworkRequest::UserAgentHeader,
            QStringLiteral("xTrust/%1").arg(version)
        );
        return request;
    };

    uiNetworkManager->get(createApiRequest(
        "https://api.github.com/repos/" +
        ApplicationConstants::RepositoryName +
        "/releases/latest"
    ));
    coreNetworkManager->get(createApiRequest(
        "https://api.github.com/repos/" +
        ApplicationConstants::CoreRepositoryName +
        "/releases/latest"
    ));
}

QString UpdateChecker::normalizeVersionTag(const QString &tag)
{
    return tag.startsWith('v') ? tag.mid(1) : tag;
}

std::optional<QString> UpdateChecker::parseReleaseVersion(
    const QByteArray &payload
)
{
    const std::optional<ReleaseInfo> releaseInfo = parseReleaseInfo(payload);
    if (!releaseInfo.has_value())
    {
        return std::nullopt;
    }
    return releaseInfo->version;
}

std::optional<ReleaseInfo> UpdateChecker::parseReleaseInfo(
    const QByteArray &payload
)
{
    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        return std::nullopt;
    }

    const QJsonObject root = document.object();
    const QJsonValue tagValue = root.value(QStringLiteral("tag_name"));
    if (!tagValue.isString())
    {
        return std::nullopt;
    }

    const QString tagName = tagValue.toString().trimmed();
    const QString version = normalizeVersionTag(tagName);
    if (version.isEmpty())
    {
        return std::nullopt;
    }

    ReleaseInfo info;
    info.tagName = tagName;
    info.version = version;

    const QJsonValue bodyValue = root.value(QStringLiteral("body"));
    if (bodyValue.isString())
    {
        info.releaseNotes = bodyValue.toString();
    }

    const QJsonValue htmlUrlValue = root.value(QStringLiteral("html_url"));
    if (htmlUrlValue.isString())
    {
        info.htmlUrl = htmlUrlValue.toString().trimmed();
    }

    const QJsonValue assetsValue = root.value(QStringLiteral("assets"));
    if (assetsValue.isArray())
    {
        const QJsonArray assetsArray = assetsValue.toArray();
        info.assets.reserve(assetsArray.size());
        for (const QJsonValue &assetValue : assetsArray)
        {
            if (!assetValue.isObject())
            {
                continue;
            }
            const QJsonObject assetObject = assetValue.toObject();
            const QJsonValue nameValue = assetObject.value(QStringLiteral("name"));
            const QJsonValue urlValue =
                assetObject.value(QStringLiteral("browser_download_url"));
            if (!nameValue.isString() || !urlValue.isString())
            {
                continue;
            }

            const QString assetName = nameValue.toString().trimmed();
            const QString downloadUrl = urlValue.toString().trimmed();
            if (assetName.isEmpty() || downloadUrl.isEmpty())
            {
                continue;
            }

            ReleaseAsset asset;
            asset.name = assetName;
            asset.downloadUrl = downloadUrl;
            const QJsonValue sizeValue = assetObject.value(QStringLiteral("size"));
            if (sizeValue.isDouble() || sizeValue.isString())
            {
                const qint64 parsedSize = sizeValue.toInteger(-1);
                if (parsedSize >= 0)
                {
                    asset.size = parsedSize;
                }
            }
            info.assets.append(asset);
        }
    }

    return info;
}

bool UpdateChecker::isNewerVersion(const QString &currentVersion, const QString &latestVersion)
{
    qsizetype currentSuffix = 0;
    qsizetype latestSuffix = 0;
    const QVersionNumber current = QVersionNumber::fromString(currentVersion, &currentSuffix);
    const QVersionNumber latest = QVersionNumber::fromString(latestVersion, &latestSuffix);

    if (latest != current)
    {
        return latest > current;
    }

    const QString currentSuffixText =
        normalizedSuffix(currentVersion, currentSuffix);
    const QString latestSuffixText =
        normalizedSuffix(latestVersion, latestSuffix);
    const VersionSuffixKind currentKind = suffixKind(currentSuffixText);
    const VersionSuffixKind latestKind = suffixKind(latestSuffixText);
    if (latestKind != currentKind)
    {
        return latestKind > currentKind;
    }
    return compareSuffixes(currentSuffixText, latestSuffixText) < 0;
}

void UpdateChecker::handleUiReply(QNetworkReply *reply)
{
    if (reply->error() != QNetworkReply::NoError)
    {
        const QString reason = reply->errorString();
        qWarning().noquote() << "检查 UI 更新失败。原因是：" + reason;
        versions.uiLatest = QStringLiteral("检查失败");
        reply->deleteLater();
        emit checkFailed(UpdateComponent::Ui, reason);
        emit versionInfoChanged(versions);
        return;
    }

    const std::optional<ReleaseInfo> releaseInfo =
        parseReleaseInfo(reply->readAll());
    reply->deleteLater();
    if (!releaseInfo.has_value())
    {
        const QString reason =
            QStringLiteral("响应中缺少有效的版本标签");
        qWarning().noquote() << "检查 UI 更新失败。原因是：" + reason;
        versions.uiLatest = QStringLiteral("检查失败");
        emit checkFailed(UpdateComponent::Ui, reason);
        emit versionInfoChanged(versions);
        return;
    }

    qInfo().noquote()
        << "检查 UI 更新成功。最新版本：" + releaseInfo->version;
    versions.uiLatest = releaseInfo->version;
    emit versionInfoChanged(versions);

    if (isNewerVersion(versions.uiVersion, releaseInfo->version))
    {
        emit uiUpdateAvailable(releaseInfo->version);
        emit uiReleaseAvailable(*releaseInfo);
    }
    else
    {
        emit uiUpToDate(versions.uiVersion, releaseInfo->version);
    }
}

void UpdateChecker::handleCoreReply(QNetworkReply *reply)
{
    if (reply->error() != QNetworkReply::NoError)
    {
        const QString reason = reply->errorString();
        qWarning().noquote() << "检查核心更新失败。原因是：" + reason;
        versions.coreLatest = QStringLiteral("检查失败");
        reply->deleteLater();
        emit checkFailed(UpdateComponent::Core, reason);
        emit versionInfoChanged(versions);
        return;
    }

    const std::optional<QString> latestVersion =
        parseReleaseVersion(reply->readAll());
    reply->deleteLater();
    if (!latestVersion.has_value())
    {
        const QString reason =
            QStringLiteral("响应中缺少有效的版本标签");
        qWarning().noquote() << "检查核心更新失败。原因是：" + reason;
        versions.coreLatest = QStringLiteral("检查失败");
        emit checkFailed(UpdateComponent::Core, reason);
        emit versionInfoChanged(versions);
        return;
    }

    qInfo().noquote()
        << "检查核心更新成功。最新版本：" + *latestVersion;
    versions.coreLatest = *latestVersion;
    coreLatestResolved = true;
    emit versionInfoChanged(versions);

    logCoreUpdateIfReady();
}

void UpdateChecker::startCoreVersionCheck()
{
    ++coreVersionGeneration;
    const quint64 generation = coreVersionGeneration;

    if (coreVersionTimeoutTimer != nullptr)
    {
        coreVersionTimeoutTimer->stop();
    }
    if (coreVersionProcess != nullptr)
    {
        coreVersionProcess->disconnect(this);
        if (coreVersionProcess->state() != QProcess::NotRunning)
        {
            coreVersionProcess->kill();
            coreVersionProcess->waitForFinished(1000);
        }
        coreVersionProcess->deleteLater();
        coreVersionProcess = nullptr;
    }

    auto *process = new QProcess(this);
    coreVersionProcess = process;

    connect(process, &QProcess::errorOccurred, this, [this, process, generation](QProcess::ProcessError)
    {
        if (generation != coreVersionGeneration || coreVersionProcess != process)
        {
            return;
        }
        if (coreVersionTimeoutTimer != nullptr)
        {
            coreVersionTimeoutTimer->stop();
        }
        ++coreVersionGeneration;
        qWarning().noquote() << "检查核心版本失败：核心无法启动";
        versions.coreVersion = QStringLiteral("错误");
        coreVersionResolved = false;
        emit versionInfoChanged(versions);
    });

    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process, generation](int, QProcess::ExitStatus)
            {
                if (generation != coreVersionGeneration || coreVersionProcess != process)
                {
                    return;
                }
                if (coreVersionTimeoutTimer != nullptr)
                {
                    coreVersionTimeoutTimer->stop();
                }

                try
                {
                    versions.coreVersion = CoreExecutable::parseVersionOutput(
                        process->readAllStandardOutput(),
                        process->readAllStandardError()
                    );
                    coreVersionResolved = true;
                    qInfo().noquote() << "检查核心版本成功：" + versions.coreVersion;
                }
                catch (const std::runtime_error &error)
                {
                    coreVersionResolved = false;
                    qWarning().noquote() << "检查核心版本失败：" + QString::fromUtf8(error.what());
                    versions.coreVersion = QStringLiteral("错误");
                }
                emit versionInfoChanged(versions);
                logCoreUpdateIfReady();
            });

    process->start(CoreExecutable::path(), {QStringLiteral("-version")});
    if (coreVersionTimeoutTimer != nullptr)
    {
        coreVersionTimeoutTimer->start(3000);
    }
}

void UpdateChecker::logCoreUpdateIfReady()
{
    if (coreUpdateLogged || !coreVersionResolved || !coreLatestResolved)
    {
        return;
    }
    if (isNewerVersion(versions.coreVersion, versions.coreLatest))
    {
        coreUpdateLogged = true;
        qInfo().noquote() << "核心版本存在更新，可手动更新或通知开发者更新。";
    }
}
