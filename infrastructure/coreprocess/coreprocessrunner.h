#ifndef COREPROCESSRUNNER_H
#define COREPROCESSRUNNER_H

#include <QtCore>
#include <memory>

#include "application/coreprocess.h"
#include "infrastructure/coreprocess/coreoutputbuffer.h"

class Socks5HealthProxy;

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
    QString copyCoreForAppImage(const QString &programPath);

    void processOutput(CoreOutputBuffer &buffer, const QByteArray &data, bool flushPending = false);

    void processOutputLines(const QList<QByteArray> &lines);

    QProcess *coreProcess;

    std::unique_ptr<QTemporaryDir> tempDir;
    Socks5HealthProxy *socks5HealthProxy = nullptr;

    CoreOutputBuffer standardOutputBuffer;
    CoreOutputBuffer standardErrorBuffer;
    bool stopRequested = false;
    bool authExpiredReported = false;
    quint64 processGeneration = 0;

};

#endif // COREPROCESSRUNNER_H
