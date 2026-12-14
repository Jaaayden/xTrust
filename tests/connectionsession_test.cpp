#include <QCoreApplication>
#include <QDebug>

#include "application/connectionsession.h"

namespace
{
class FakeCoreProcess : public CoreProcess
{
public:
    int startCalls = 0;
    int stopCalls = 0;
    QByteArray lastInput;

    void start(const ConnectionProfile &) override
    {
        ++startCalls;
        emit started();
    }

    void stop() override
    {
        ++stopCalls;
    }

    void writeInput(const QByteArray &data) override
    {
        lastInput = data;
    }

    void complete()
    {
        emit finished();
    }

    void establishConnection()
    {
        emit connectionEstablished();
    }

    void requestSudoPassword()
    {
        emit askSudoPass();
    }
};

bool delegatesProcessLifecycleThroughPort()
{
    auto *coreProcess = new FakeCoreProcess();
    ConnectionSession session(coreProcess);
    ConnectionProfile profile;
    int finishedCalls = 0;
    QObject::connect(
        &session,
        &ConnectionSession::finished,
        [&](CoreError) { ++finishedCalls; }
    );

    if (!session.start(profile, {})
        || coreProcess->startCalls != 1
        || session.state() != ConnectionState::Starting
        || !session.isActive()
        || session.start(profile, {}))
    {
        qCritical() << "start delegation failed";
        return false;
    }

    coreProcess->establishConnection();
    if (session.state() != ConnectionState::Running)
    {
        qCritical() << "connection establishment was not reflected";
        return false;
    }

    session.submitInput("input");
    session.stop();
    if (coreProcess->lastInput != "input"
        || coreProcess->stopCalls != 1
        || session.state() != ConnectionState::Stopping)
    {
        qCritical() << "input or stop delegation failed";
        return false;
    }

    coreProcess->complete();
    if (finishedCalls != 1
        || session.state() != ConnectionState::Disconnected
        || session.isActive())
    {
        qCritical() << "completion delegation failed";
        return false;
    }
    return true;
}

bool distinguishesInterruptedConnectionFromStartupFailure()
{
    auto *coreProcess = new FakeCoreProcess();
    ConnectionSession session(coreProcess);
    ConnectionProfile profile;

    session.start(profile, {});
    coreProcess->establishConnection();
    emit coreProcess->error(CoreError::OTHER);
    coreProcess->complete();

    if (session.state() != ConnectionState::Interrupted)
    {
        qCritical() << "established connection was reported as startup failure";
        return false;
    }
    return true;
}

bool emptySudoPasswordStopsTheSession()
{
    auto *coreProcess = new FakeCoreProcess();
    ConnectionSession session(coreProcess);
    ConnectionProfile profile;

    if (!session.start(profile, {}))
    {
        qCritical() << "failed to start session for sudo cancellation";
        return false;
    }

    coreProcess->requestSudoPassword();
    session.submitSudoPassword({}, false);
    if (coreProcess->stopCalls != 1
        || session.state() != ConnectionState::Stopping)
    {
        qCritical() << "empty sudo password did not stop the session";
        return false;
    }
    return true;
}

bool cancelledInteractiveInputSubmitsNewlineBeforeStopping()
{
    auto *coreProcess = new FakeCoreProcess();
    ConnectionSession session(coreProcess);
    ConnectionProfile profile;

    if (!session.start(profile, {}))
    {
        qCritical() << "failed to start session for interactive input cancellation";
        return false;
    }

    session.cancelInteractiveInput();
    if (coreProcess->lastInput != "\r\n"
        || coreProcess->stopCalls != 1
        || session.state() != ConnectionState::Stopping)
    {
        qCritical() << "interactive input cancellation did not submit a newline and stop";
        return false;
    }
    return true;
}

bool authExpiredWhileRunningStopsCoreAndMarksInterrupted()
{
    auto *coreProcess = new FakeCoreProcess();
    ConnectionSession session(coreProcess);
    ConnectionProfile profile;

    session.start(profile, {});
    coreProcess->establishConnection();
    emit coreProcess->error(CoreError::AUTH_EXPIRED);
    emit coreProcess->error(CoreError::AUTH_EXPIRED);
    if (coreProcess->stopCalls != 1)
    {
        qCritical() << "expected AUTH_EXPIRED while running to stop core process once, got:"
                    << coreProcess->stopCalls;
        return false;
    }

    coreProcess->complete();
    if (session.state() != ConnectionState::Interrupted || session.isActive())
    {
        qCritical() << "expected AUTH_EXPIRED without reconnect to mark session Interrupted";
        return false;
    }
    return true;
}

bool authExpiredWithAutoReconnectSchedulesReconnect()
{
    auto *coreProcess = new FakeCoreProcess();
    ConnectionSession session(coreProcess);
    ConnectionProfile profile;

    int reconnectCalls = 0;
    QObject::connect(
        &session,
        &ConnectionSession::reconnectScheduled,
        [&](int) { ++reconnectCalls; }
    );

    session.start(profile, {true, 5000});
    coreProcess->establishConnection();
    emit coreProcess->error(CoreError::AUTH_EXPIRED);
    if (coreProcess->stopCalls != 1)
    {
        qCritical() << "expected AUTH_EXPIRED with reconnect to stop core process";
        return false;
    }

    coreProcess->complete();
    if (session.state() != ConnectionState::Reconnecting
        || reconnectCalls != 1
        || !session.isActive())
    {
        qCritical() << "expected AUTH_EXPIRED with auto reconnect to schedule reconnect";
        return false;
    }
    return true;
}

bool tunnelHealthChangesUpdateSessionStateAndForwardSignal()
{
    auto *coreProcess = new FakeCoreProcess();
    ConnectionSession session(coreProcess);
    ConnectionProfile profile;

    int healthSignals = 0;
    bool lastHealthy = true;
    QString lastReason;
    QObject::connect(
        &session,
        &ConnectionSession::tunnelHealthChanged,
        [&](bool healthy, const QString &reason)
        {
            ++healthSignals;
            lastHealthy = healthy;
            lastReason = reason;
        }
    );

    session.start(profile, {});
    coreProcess->establishConnection();
    emit coreProcess->tunnelHealthChanged(false, QStringLiteral("keepalive_failed"));
    if (session.state() != ConnectionState::Degraded
        || healthSignals != 1
        || lastHealthy
        || lastReason != QLatin1String("keepalive_failed"))
    {
        qCritical() << "tunnelHealthChangesUpdateSessionStateAndForwardSignal failed on degrade";
        return false;
    }

    emit coreProcess->tunnelHealthChanged(true, QStringLiteral("keepalive_ok"));
    if (session.state() != ConnectionState::Running
        || healthSignals != 2
        || !lastHealthy
        || lastReason != QLatin1String("keepalive_ok"))
    {
        qCritical() << "tunnelHealthChangesUpdateSessionStateAndForwardSignal failed on recover";
        return false;
    }
    return true;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    return delegatesProcessLifecycleThroughPort()
        && distinguishesInterruptedConnectionFromStartupFailure()
        && emptySudoPasswordStopsTheSession()
        && cancelledInteractiveInputSubmitsNewlineBeforeStopping()
        && authExpiredWhileRunningStopsCoreAndMarksInterrupted()
        && authExpiredWithAutoReconnectSchedulesReconnect()
        && tunnelHealthChangesUpdateSessionStateAndForwardSignal() ? 0 : 1;
}
