#include "applicationlogfile.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QMetaObject>
#include <QThread>

namespace
{
QString currentTimestamp()
{
    return QDateTime::currentDateTime().toString("yyyy/MM/dd hh:mm:ss");
}
}

ApplicationLogFile::ApplicationLogFile(
    const QString &filePath,
    QObject *parent,
    qint64 maxFileSizeBytes
)
    : QObject(parent),
      file(filePath),
      maxFileSizeBytes(qMax<qint64>(1024, maxFileSizeBytes))
{
    const QFileInfo info(filePath);
    if (info.exists() && info.size() >= this->maxFileSizeBytes)
    {
        const QString rotatedPath = filePath + QStringLiteral(".1");
        QFile::remove(rotatedPath);
        QFile::rename(filePath, rotatedPath);
    }
    openLogFile(true);
}

ApplicationLogFile::~ApplicationLogFile()
{
    if (file.isOpen())
    {
        appendEntry("=== Log ended at " + currentTimestamp() + " ===");
        stream.flush();
        file.close();
    }
}

QString ApplicationLogFile::filePath() const
{
    return file.fileName();
}

bool ApplicationLogFile::isOpen() const
{
    return file.isOpen();
}

bool ApplicationLogFile::openLogFile(bool writeHeader)
{
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Append))
    {
        return false;
    }

    writtenBytes = file.size();
    stream.setDevice(&file);
    stream.setEncoding(QStringConverter::Utf8);
    if (writeHeader)
    {
        const QString header =
            "=== Log started at " + currentTimestamp()
            + " with " + QCoreApplication::applicationName()
            + " " + QCoreApplication::applicationVersion()
            + " ===";
        stream << header << '\n';
        stream.flush();
        writtenBytes += header.toUtf8().size() + 1;
    }
    return true;
}

void ApplicationLogFile::rotateIfNeeded()
{
    if (!file.isOpen() || writtenBytes < maxFileSizeBytes)
    {
        return;
    }

    const QString path = file.fileName();
    stream.flush();
    stream.setDevice(nullptr);
    file.close();

    const QString rotatedPath = path + QStringLiteral(".1");
    QFile::remove(rotatedPath);
    QFile::rename(path, rotatedPath);

    if (openLogFile(false))
    {
        const QString banner = "=== Log rotated at " + currentTimestamp() + " ===";
        stream << banner << '\n';
        stream.flush();
        writtenBytes += banner.toUtf8().size() + 1;
    }
}

void ApplicationLogFile::appendEntry(const QString &entry)
{
    if (QThread::currentThread() != thread())
    {
        QMetaObject::invokeMethod(
            this,
            [this, entry]() { appendEntry(entry); },
            Qt::QueuedConnection
        );
        return;
    }

    if (!file.isOpen())
    {
        return;
    }

    rotateIfNeeded();
    if (!file.isOpen())
    {
        return;
    }

    stream << entry;
    if (!entry.endsWith('\n'))
    {
        stream << '\n';
    }
    stream.flush();
    writtenBytes += entry.toUtf8().size() + (entry.endsWith('\n') ? 0 : 1);
}
