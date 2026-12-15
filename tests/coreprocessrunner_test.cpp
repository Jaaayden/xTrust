#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>

#include "infrastructure/coreprocess/coreprocessrunner.h"

struct CoreProcessRunnerTestAccess
{
    static void setGraphCodeFile(CoreProcessRunner &runner, const QString &path)
    {
        runner.currentGraphCodeFile = path;
        runner.pendingGraphCaptchaReply = false;
    }

    static void feedStdout(CoreProcessRunner &runner, const QByteArray &data, bool flushPending = false)
    {
        runner.processOutput(runner.standardOutputBuffer, data, flushPending);
    }
};

namespace
{
bool handlesAtrustPromptFallbackWithoutSavedLine()
{
    QTemporaryDir dir;
    const QString graphPath = dir.filePath(QStringLiteral("graph.jpg"));

    CoreProcessRunner runner;
    CoreProcessRunnerTestAccess::setGraphCodeFile(runner, graphPath);

    QStringList captchaFiles;
    QObject::connect(&runner, &CoreProcess::graphCaptcha,
                     [&captchaFiles](const QString &file) { captchaFiles.append(file); });

    CoreProcessRunnerTestAccess::feedStdout(
        runner,
        QByteArrayLiteral("Please enter the graph check code JSON: ")
    );

    if (captchaFiles != QStringList{graphPath})
    {
        qCritical() << "handlesAtrustPromptFallbackWithoutSavedLine failed:" << captchaFiles;
        return false;
    }
    return true;
}

bool deduplicatesSavedLineAndAtrustPrompt()
{
    QTemporaryDir dir;
    const QString defaultPath = dir.filePath(QStringLiteral("default.jpg"));
    const QString savedPath = QStringLiteral("/tmp/g.jpg");

    CoreProcessRunner runner;
    CoreProcessRunnerTestAccess::setGraphCodeFile(runner, defaultPath);

    QStringList captchaFiles;
    QObject::connect(&runner, &CoreProcess::graphCaptcha,
                     [&captchaFiles](const QString &file) { captchaFiles.append(file); });

    CoreProcessRunnerTestAccess::feedStdout(
        runner,
        QByteArrayLiteral("Graph check code saved to /tmp/g.jpg\nPlease enter the graph check code JSON: ")
    );

    if (captchaFiles != QStringList{savedPath})
    {
        qCritical() << "deduplicatesSavedLineAndAtrustPrompt failed:" << captchaFiles;
        return false;
    }
    return true;
}

bool allowsRetryAfterWriteInput()
{
    QTemporaryDir dir;
    const QString graphPath = dir.filePath(QStringLiteral("graph.jpg"));

    CoreProcessRunner runner;
    CoreProcessRunnerTestAccess::setGraphCodeFile(runner, graphPath);

    QStringList captchaFiles;
    QObject::connect(&runner, &CoreProcess::graphCaptcha,
                     [&captchaFiles](const QString &file) { captchaFiles.append(file); });

    CoreProcessRunnerTestAccess::feedStdout(
        runner,
        QByteArrayLiteral("Graph check code saved to ") + graphPath.toUtf8()
            + QByteArrayLiteral("\nPlease enter the graph check code JSON: ")
    );
    runner.writeInput(QByteArrayLiteral("{}\n"));
    CoreProcessRunnerTestAccess::feedStdout(
        runner,
        QByteArrayLiteral("Graph check code saved to ") + graphPath.toUtf8()
            + QByteArrayLiteral("\nPlease enter the graph check code JSON: ")
    );

    if (captchaFiles != QStringList{graphPath, graphPath})
    {
        qCritical() << "allowsRetryAfterWriteInput failed:" << captchaFiles;
        return false;
    }
    return true;
}

bool deduplicatesEasyConnectSavedLineAndRandCode()
{
    QTemporaryDir dir;
    const QString graphPath = dir.filePath(QStringLiteral("graph.jpg"));

    CoreProcessRunner runner;
    CoreProcessRunnerTestAccess::setGraphCodeFile(runner, graphPath);

    QStringList captchaFiles;
    int randCodeCount = 0;
    QObject::connect(&runner, &CoreProcess::graphCaptcha,
                     [&captchaFiles](const QString &file) { captchaFiles.append(file); });
    QObject::connect(&runner, &CoreProcess::randCode,
                     [&randCodeCount]() { ++randCodeCount; });

    CoreProcessRunnerTestAccess::feedStdout(
        runner,
        QByteArrayLiteral("Graph check code saved to ") + graphPath.toUtf8()
            + QByteArrayLiteral("\nPlease enter rand code: ")
    );

    if (captchaFiles != QStringList{graphPath} || randCodeCount != 0)
    {
        qCritical() << "deduplicatesEasyConnectSavedLineAndRandCode failed:"
                    << captchaFiles << randCodeCount;
        return false;
    }
    return true;
}

bool routesEasyConnectRandCodeBasedOnGraphFilePresence()
{
    QTemporaryDir dir;
    const QString graphPath = dir.filePath(QStringLiteral("graph.jpg"));
    {
        QFile file(graphPath);
        if (!file.open(QIODevice::WriteOnly))
        {
            qCritical() << "failed to create temp graph file";
            return false;
        }
        file.write("img");
    }

    CoreProcessRunner runnerWithFile;
    CoreProcessRunnerTestAccess::setGraphCodeFile(runnerWithFile, graphPath);

    QStringList captchaFiles;
    int randWithFile = 0;
    QObject::connect(&runnerWithFile, &CoreProcess::graphCaptcha,
                     [&captchaFiles](const QString &file) { captchaFiles.append(file); });
    QObject::connect(&runnerWithFile, &CoreProcess::randCode,
                     [&randWithFile]() { ++randWithFile; });

    CoreProcessRunnerTestAccess::feedStdout(
        runnerWithFile,
        QByteArrayLiteral("Please enter rand code: ")
    );
    if (captchaFiles != QStringList{graphPath} || randWithFile != 0)
    {
        qCritical() << "routesEasyConnectRandCodeBasedOnGraphFilePresence (with file) failed:"
                    << captchaFiles << randWithFile;
        return false;
    }

    QFile::remove(graphPath);

    CoreProcessRunner runnerWithoutFile;
    CoreProcessRunnerTestAccess::setGraphCodeFile(runnerWithoutFile, graphPath);

    QStringList noFileCaptchas;
    int randWithoutFile = 0;
    QObject::connect(&runnerWithoutFile, &CoreProcess::graphCaptcha,
                     [&noFileCaptchas](const QString &file) { noFileCaptchas.append(file); });
    QObject::connect(&runnerWithoutFile, &CoreProcess::randCode,
                     [&randWithoutFile]() { ++randWithoutFile; });

    CoreProcessRunnerTestAccess::feedStdout(
        runnerWithoutFile,
        QByteArrayLiteral("Please enter rand code: ")
    );
    if (!noFileCaptchas.isEmpty() || randWithoutFile != 1)
    {
        qCritical() << "routesEasyConnectRandCodeBasedOnGraphFilePresence (without file) failed:"
                    << noFileCaptchas << randWithoutFile;
        return false;
    }

    return true;
}
} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    return handlesAtrustPromptFallbackWithoutSavedLine()
               && deduplicatesSavedLineAndAtrustPrompt()
               && allowsRetryAfterWriteInput()
               && deduplicatesEasyConnectSavedLineAndRandCode()
               && routesEasyConnectRandCodeBasedOnGraphFilePresence()
           ? 0
           : 1;
}
