#include <QCoreApplication>
#include <QDebug>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QThread>
#include <tuple>

#include "application/applicationlogger.h"

Q_LOGGING_CATEGORY(backgroundLog, "logger.background")

namespace
{
bool publishesQtAndCoreEntries()
{
    QStringList entries;
    {
        ApplicationLogger logger;
        QObject::connect(&logger, &ApplicationLogger::entryAdded,
                         [&entries](const QString &entry) { entries.append(entry); });

        qInfo().noquote() << "application event";
        QThread *loggingThread = QThread::create(
            []() { qCWarning(backgroundLog).noquote() << "background warning"; }
        );
        loggingThread->start();
        loggingThread->wait();
        delete loggingThread;
        QCoreApplication::processEvents();

        logger.appendCoreOutput("standard output\ncontinued standard output");
        logger.appendCoreOutput("error output");
    }

    const QString timestampPattern = R"(\d{4}/\d{2}/\d{2} \d{2}:\d{2}:\d{2})";
    const bool entriesArePublished = entries.size() == 4
        && QRegularExpression(
               "^\\[INFO\\] " + timestampPattern + " application event$"
           ).match(entries.at(0)).hasMatch()
        && QRegularExpression(
               "^\\[WARNING\\] " + timestampPattern + " background warning$"
           ).match(entries.at(1)).hasMatch()
        && entries.at(2) == "[CORE] standard output\n[CORE] continued standard output"
        && entries.at(3) == "[CORE] error output";

    if (!entriesArePublished)
    {
        qCritical() << "publishesQtAndCoreEntries failed";
        return false;
    }
    return true;
}

bool emitsProfileScopedEntries()
{
    QList<std::tuple<bool, QString, QString>> tagged;
    {
        ApplicationLogger logger;
        QObject::connect(
            &logger,
            &ApplicationLogger::taggedEntryAdded,
            [&tagged](bool scoped, const QString &id, const QString &entry)
            {
                tagged.append({scoped, id, entry});
            }
        );

        qInfo().noquote() << "global message";
        logger.appendCoreOutput("", "默认", "line1\nline2");
        logger.appendProfileInfo("vpn2", "vpn2", "started");
        QCoreApplication::processEvents();
    }

    const bool ok = tagged.size() == 3
        && !std::get<0>(tagged.at(0))
        && std::get<0>(tagged.at(1))
        && std::get<1>(tagged.at(1)) == ""
        && std::get<2>(tagged.at(1)) == "[CORE][默认] line1\n[CORE][默认] line2"
        && std::get<0>(tagged.at(2))
        && std::get<1>(tagged.at(2)) == "vpn2"
        && std::get<2>(tagged.at(2)).contains("[vpn2] started");
    if (!ok)
    {
        qCritical() << "emitsProfileScopedEntries failed";
    }
    return ok;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("LoggerTest");
    QCoreApplication::setApplicationVersion("1.0");
    return publishesQtAndCoreEntries() && emitsProfileScopedEntries() ? 0 : 1;
}
