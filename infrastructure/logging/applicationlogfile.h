#ifndef APPLICATIONLOGFILE_H
#define APPLICATIONLOGFILE_H

#include <QFile>
#include <QObject>
#include <QTextStream>

class ApplicationLogFile : public QObject
{
Q_OBJECT

public:
    static constexpr qint64 DefaultMaxFileSizeBytes = 5 * 1024 * 1024;

    explicit ApplicationLogFile(
        const QString &filePath,
        QObject *parent = nullptr,
        qint64 maxFileSizeBytes = DefaultMaxFileSizeBytes
    );
    ~ApplicationLogFile() override;

    QString filePath() const;
    bool isOpen() const;

    void appendEntry(const QString &entry);

private:
    bool openLogFile(bool writeHeader);
    void rotateIfNeeded();

    QFile file;
    QTextStream stream;
    qint64 maxFileSizeBytes = DefaultMaxFileSizeBytes;
    qint64 writtenBytes = 0;
};

#endif // APPLICATIONLOGFILE_H
