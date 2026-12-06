#include <QCoreApplication>
#include <QDebug>
#include <QList>

#include "application/connectionmanager.h"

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

    void establish()
    {
        emit connectionEstablished();
    }

    void finishProcess()
    {
        emit finished();
    }

    void emitOutput(const QString &text)
    {
        emit outputRead(text);
    }

    void requestSms()
    {
        emit smsCode(false);
    }
};

ConnectionProfile makeProfile(const QString &id, int socks, int http, bool tun = false)
{
    ConnectionProfile profile;
    profile.profileId = id;
    profile.proxy.socksBind = QString("127.0.0.1:%1").arg(socks);
    profile.proxy.httpBind = QString("127.0.0.1:%1").arg(http);
    profile.tunnel.tunMode = tun;
    return profile;
}

bool managesConcurrentSessionsIndependently()
{
    QList<FakeCoreProcess *> processes;
    ConnectionManager manager([&processes]() -> CoreProcess *
    {
        auto *proc = new FakeCoreProcess();
        processes.append(proc);
        return proc;
    });

    QString lastOutputProfile;
    QString lastSmsProfile;
    QObject::connect(&manager, &ConnectionManager::outputRead,
                     [&](const QString &id, const QString &) { lastOutputProfile = id; });
    QObject::connect(&manager, &ConnectionManager::smsCode,
                     [&](const QString &id, bool) { lastSmsProfile = id; });

    const auto startA = manager.startSession("", "默认", makeProfile("", 11080, 11081), {});
    const auto startB = manager.startSession("vpn2", "vpn2", makeProfile("vpn2", 11082, 11083), {});
    if (!startA.started || !startB.started || processes.size() != 2)
    {
        qCritical() << "failed to start two concurrent sessions";
        return false;
    }

    processes[0]->establish();
    processes[1]->requestSms();
    if (manager.state("") != ConnectionState::Running
        || manager.state("vpn2") != ConnectionState::Starting
        || lastSmsProfile != "vpn2")
    {
        qCritical() << "concurrent session states or signals mixed up";
        return false;
    }

    manager.submitInput("vpn2", "123456\n");
    if (processes[1]->lastInput != "123456\n" || !processes[0]->lastInput.isEmpty())
    {
        qCritical() << "input was routed to wrong session";
        return false;
    }

    processes[1]->emitOutput("hello from vpn2");
    if (lastOutputProfile != "vpn2")
    {
        qCritical() << "output tag mismatch";
        return false;
    }

    manager.stopSession("");
    processes[0]->finishProcess();
    if (manager.isActive("") || !manager.isActive("vpn2"))
    {
        qCritical() << "stopping one session affected the other";
        return false;
    }

    manager.stopAll();
    processes[1]->finishProcess();
    if (manager.hasAnyActiveSession())
    {
        qCritical() << "stopAll did not stop remaining session";
        return false;
    }

    return true;
}

bool rejectsPortAndTunConflicts()
{
    ConnectionManager manager([]() -> CoreProcess *
    {
        return new FakeCoreProcess();
    });

    const auto first = manager.startSession(
        "",
        "默认",
        makeProfile("", 11080, 11081, true),
        {}
    );
    if (!first.started)
    {
        qCritical() << "initial session failed to start";
        return false;
    }

    const auto portConflict = manager.startSession(
        "vpn2",
        "vpn2",
        makeProfile("vpn2", 11082, 11081, false),
        {}
    );
    if (portConflict.started
        || portConflict.conflict.kind != ConflictKind::PortConflict)
    {
        qCritical() << "overlapping HTTP port was not blocked";
        return false;
    }

    const auto tunConflict = manager.startSession(
        "vpn2",
        "vpn2",
        makeProfile("vpn2", 11082, 11083, true),
        {}
    );
    if (tunConflict.started
        || tunConflict.conflict.kind != ConflictKind::TunModeConflict)
    {
        qCritical() << "second TUN session was not blocked";
        return false;
    }

    const auto disjointNonTun = manager.startSession(
        "vpn2",
        "vpn2",
        makeProfile("vpn2", 11082, 11083, false),
        {}
    );
    if (!disjointNonTun.started)
    {
        qCritical() << "non-TUN disjoint port session should succeed";
        return false;
    }

    return true;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    return managesConcurrentSessionsIndependently()
        && rejectsPortAndTunConflicts() ? 0 : 1;
}
