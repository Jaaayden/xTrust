#ifndef APPLICATIONLOGGER_H
#define APPLICATIONLOGGER_H

#include <QLoggingCategory>
#include <QObject>
#include <QTextStream>

class ApplicationLogger : public QObject
{
Q_OBJECT

public:
    explicit ApplicationLogger(QObject *parent = nullptr);
    ~ApplicationLogger() override;

    void appendCoreOutput(const QString &output);
    void appendCoreOutput(
        const QString &profileId,
        const QString &displayName,
        const QString &output
    );
    void appendProfileInfo(
        const QString &profileId,
        const QString &displayName,
        const QString &message
    );

signals:
    void entryAdded(const QString &entry);
    void taggedEntryAdded(
        bool isProfileScoped,
        const QString &profileId,
        const QString &entry
    );

private:
    static void qtMessageHandler(
        QtMsgType type,
        const QMessageLogContext &context,
        const QString &message
    );

    void appendQtMessage(QtMsgType type, const QString &message);
    void appendMessage(
        const QString &prefix,
        const QString &message,
        bool isProfileScoped = false,
        const QString &profileId = {}
    );
    void publishEntry(
        const QString &entry,
        bool isProfileScoped = false,
        const QString &profileId = {}
    );
    void writeStandardOutput(const QString &output);

    QTextStream standardOutput;
    QtMessageHandler previousMessageHandler = nullptr;
};

#endif // APPLICATIONLOGGER_H
