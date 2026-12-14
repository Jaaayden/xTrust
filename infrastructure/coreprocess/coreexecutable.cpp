#include "coreexecutable.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>
#include <QSysInfo>

#include <stdexcept>

QString CoreExecutable::path()
{
    const bool isWindows = QSysInfo::productType() == "windows";
    const QString primaryName = isWindows ? QStringLiteral("xtrust-core.exe")
                                          : QStringLiteral("xtrust-core");
    const QString bundledPrimary = QCoreApplication::applicationDirPath() + "/" + primaryName;
    if (QFileInfo::exists(bundledPrimary))
    {
        return bundledPrimary;
    }

    const QString legacyName = isWindows ? QStringLiteral("zju-connect.exe")
                                         : QStringLiteral("zju-connect");
    const QString bundledLegacy = QCoreApplication::applicationDirPath() + "/" + legacyName;
    if (QFileInfo::exists(bundledLegacy))
    {
        return bundledLegacy;
    }

    return primaryName;
}

QString CoreExecutable::parseVersionOutput(const QByteArray &stdOut, const QByteArray &stdErr)
{
    if (!stdErr.isEmpty())
    {
        throw std::runtime_error(stdErr.constData());
    }

    const QString output = QString::fromUtf8(stdOut).trimmed();
    const QStringList prefixes{
        QStringLiteral("xTrust Core v"),
        QStringLiteral("xTrust Core "),
        QStringLiteral("ZJU Connect v"),
    };
    for (const QString &prefix : prefixes)
    {
        if (output.startsWith(prefix))
        {
            const QString version = output.mid(prefix.size()).trimmed();
            if (!version.isEmpty())
            {
                return version;
            }
        }
    }

    throw std::runtime_error("无法解析核心版本号");
}

QString CoreExecutable::version(QObject *parent)
{
    QProcess process(parent);
    process.start(path(), {"-version"});
    if (!process.waitForStarted(3000))
    {
        throw std::runtime_error("核心无法启动");
    }
    if (!process.waitForFinished(3000))
    {
        process.kill();
        process.waitForFinished(1000);
        throw std::runtime_error("核心运行超时");
    }

    return parseVersionOutput(
        process.readAllStandardOutput(),
        process.readAllStandardError()
    );
}
