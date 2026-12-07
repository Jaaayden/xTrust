#include "coreexecutable.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>
#include <QSysInfo>

#include <stdexcept>

QString CoreExecutable::path()
{
    const QString fileName =
        QSysInfo::productType() == "windows" ? "zju-connect.exe" : "zju-connect";
    const QString bundledPath = QCoreApplication::applicationDirPath() + "/" + fileName;
    return QFileInfo::exists(bundledPath) ? bundledPath : fileName;
}

QString CoreExecutable::parseVersionOutput(const QByteArray &stdOut, const QByteArray &stdErr)
{
    if (!stdErr.isEmpty())
    {
        throw std::runtime_error(stdErr.constData());
    }

    const QString output = QString::fromUtf8(stdOut);
    const QString prefix("ZJU Connect v");
    if (!output.startsWith(prefix))
    {
        throw std::runtime_error("无法解析核心版本号");
    }
    return output.mid(prefix.size()).trimmed();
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
