#include <QCoreApplication>
#include <QDebug>

#include "infrastructure/update/updatechecker.h"

namespace
{
bool normalizesTags()
{
    const bool passed =
        UpdateChecker::normalizeVersionTag("v1.2.3") == "1.2.3"
        && UpdateChecker::normalizeVersionTag("1.2.3") == "1.2.3";
    if (!passed)
    {
        qCritical() << "normalizesTags failed";
    }
    return passed;
}

bool validatesReleaseResponses()
{
    const std::optional<QString> version =
        UpdateChecker::parseReleaseVersion(R"({"tag_name":"v1.2.3"})");
    const bool passed =
        version == std::optional<QString>("1.2.3")
        && !UpdateChecker::parseReleaseVersion("not json").has_value()
        && !UpdateChecker::parseReleaseVersion("{}").has_value()
        && !UpdateChecker::parseReleaseVersion(
            R"({"tag_name":""})"
        ).has_value()
        && !UpdateChecker::parseReleaseVersion(
            R"({"tag_name":42})"
        ).has_value();
    if (!passed)
    {
        qCritical() << "validatesReleaseResponses failed";
    }
    return passed;
}

bool comparesVersions()
{
    struct VersionComparison
    {
        QString current;
        QString latest;
        bool expected;
    };
    const QList<VersionComparison> comparisons{
        {"1.2.3", "1.2.4", true},
        {"1.2.3-beta", "1.2.3", true},
        {"1.2.3-pre.2", "1.2.3-pre.10", true},
        {"1.2.3", "1.2.3-hotfix", true},
        {"1.2.3-hotfix.2", "1.2.3-hotfix.10", true},
        {"1.2.3", "1.2.3", false},
        {"1.2.3", "1.2.3-beta", false},
        {"1.2.3-hotfix", "1.2.3", false},
        {"1.3.0", "1.2.9", false}
    };

    for (const VersionComparison &comparison : comparisons)
    {
        const bool actual = UpdateChecker::isNewerVersion(
            comparison.current,
            comparison.latest
        );
        if (actual != comparison.expected)
        {
            qCritical()
                << "comparesVersions failed:"
                << comparison.current
                << comparison.latest
                << "expected" << comparison.expected
                << "actual" << actual;
            return false;
        }
    }
    return true;
}

bool parsesFullReleaseInfo()
{
    const QByteArray payload = R"({
        "tag_name": "v2.4.0",
        "html_url": "https://github.com/chenx-dust/EZ4Connect/releases/tag/v2.4.0",
        "body": "## What's New\n- Auto updater",
        "assets": [
            {
                "name": "EZ4Connect-v2.4.0-macos-arm64.dmg",
                "browser_download_url": "https://example.com/EZ4Connect-v2.4.0-macos-arm64.dmg",
                "size": 12345678
            },
            {
                "name": "SHA256SUMS.txt",
                "browser_download_url": "https://example.com/SHA256SUMS.txt",
                "size": 512
            },
            {
                "name": "broken-entry-without-url"
            },
            42
        ]
    })";

    const std::optional<ReleaseInfo> info = UpdateChecker::parseReleaseInfo(payload);
    if (!info.has_value())
    {
        qCritical() << "parsesFullReleaseInfo failed: expected valid ReleaseInfo";
        return false;
    }

    const bool passed =
        info->tagName == QStringLiteral("v2.4.0")
        && info->version == QStringLiteral("2.4.0")
        && info->htmlUrl == QStringLiteral("https://github.com/chenx-dust/EZ4Connect/releases/tag/v2.4.0")
        && info->releaseNotes == QStringLiteral("## What's New\n- Auto updater")
        && info->assets.size() == 2
        && info->assets.at(0).name == QStringLiteral("EZ4Connect-v2.4.0-macos-arm64.dmg")
        && info->assets.at(0).downloadUrl == QStringLiteral("https://example.com/EZ4Connect-v2.4.0-macos-arm64.dmg")
        && info->assets.at(0).size == 12345678
        && info->assets.at(1).name == QStringLiteral("SHA256SUMS.txt")
        && info->assets.at(1).size == 512
        && !UpdateChecker::parseReleaseInfo("invalid").has_value()
        && !UpdateChecker::parseReleaseInfo(R"({"tag_name":""})").has_value();

    if (!passed)
    {
        qCritical() << "parsesFullReleaseInfo failed: field mismatch";
    }
    return passed;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    return normalizesTags()
        && validatesReleaseResponses()
        && comparesVersions()
        && parsesFullReleaseInfo() ? 0 : 1;
}
