#ifndef COREPROCESSRUNNER_H
#define COREPROCESSRUNNER_H

#include <QtCore>
#include <memory>

#include "application/coreprocess.h"
#include "infrastructure/coreprocess/coreoutputbuffer.h"

class CoreProcessRunner : public CoreProcess
{
Q_OBJECT

public:
    explicit CoreProcessRunner(QObject *parent = nullptr);

    ~CoreProcessRunner() override;

    void start(const ConnectionProfile &profile) override;

    void stop() override;

    void writeInput(const QByteArray &data) override;

private:
    friend struct CoreProcessRunnerTestAccess;

    QString copyCoreForAppImage(const QString &programPath);

    void processOutput(CoreOutputBuffer &buffer, const QByteArray &data, bool flushPending = false);

    void processOutputLines(const QList<QByteArray> &lines);

    void reportConnectionEstablished();

    void reportAuthExpired();

    QProcess *coreProcess;

    std::unique_ptr<QTemporaryDir> tempDir;

    CoreOutputBuffer standardOutputBuffer;
    CoreOutputBuffer standardErrorBuffer;
    QString currentGraphCodeFile;
    bool pendingGraphCaptchaReply = false;
    bool stopRequested = false;
    bool authExpiredReported = false;
    bool connectionEstablishedReported = false;
    quint64 processGeneration = 0;
};

#endif // COREPROCESSRUNNER_H
