#ifndef UPDATECHECKER_H
#define UPDATECHECKER_H

#include <QByteArray>
#include <QList>
#include <QMetaType>
#include <QObject>
#include <QString>

#include <optional>

class QNetworkAccessManager;
class QNetworkReply;

struct ReleaseAsset
{
    QString name;
    QString downloadUrl;
    qint64 size = 0;
};

struct ReleaseInfo
{
    QString version;
    QString tagName;
    QString releaseNotes;
    QString htmlUrl;
    QList<ReleaseAsset> assets;
};

Q_DECLARE_METATYPE(ReleaseAsset)
Q_DECLARE_METATYPE(ReleaseInfo)

struct VersionInfo
{
    QString uiVersion;
    QString uiLatest;
    QString coreVersion;
    QString coreLatest;
};

enum class UpdateComponent
{
    Ui,
    Core
};

class UpdateChecker : public QObject
{
    Q_OBJECT

public:
    explicit UpdateChecker(QObject *parent = nullptr);

    const VersionInfo &versionInfo() const;
    void markDisabled();
    void check();

    static QString normalizeVersionTag(const QString &tag);
    static std::optional<QString> parseReleaseVersion(const QByteArray &payload);
    static std::optional<ReleaseInfo> parseReleaseInfo(const QByteArray &payload);
    static bool isNewerVersion(const QString &currentVersion, const QString &latestVersion);

signals:
    void versionInfoChanged(const VersionInfo &versionInfo);
    void checkFailed(UpdateComponent component, const QString &reason);
    void uiUpdateAvailable(const QString &version);
    void uiReleaseAvailable(const ReleaseInfo &releaseInfo);
    void uiUpToDate(const QString &currentVersion, const QString &latestVersion);

private:
    void handleUiReply(QNetworkReply *reply);
    void handleCoreReply(QNetworkReply *reply);

    VersionInfo versions;
    QNetworkAccessManager *uiNetworkManager;
    QNetworkAccessManager *coreNetworkManager;
};

#endif // UPDATECHECKER_H
