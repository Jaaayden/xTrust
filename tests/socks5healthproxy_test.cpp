#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include "infrastructure/network/socks5healthproxy.h"

namespace
{
bool waitForCondition(const std::function<bool()> &predicate, int timeoutMs = 2000)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return predicate();
}

QByteArray buildDomainConnectRequest(const QByteArray &domain, quint16 port)
{
    QByteArray req;
    req.append(char(0x05));
    req.append(char(0x01));
    req.append(char(0x00));
    req.append(char(0x03));
    req.append(char(static_cast<quint8>(domain.size())));
    req.append(domain);
    req.append(char((port >> 8) & 0xFF));
    req.append(char(port & 0xFF));
    return req;
}

class MockUpstreamSocksServer : public QObject
{
public:
    explicit MockUpstreamSocksServer(QObject *parent = nullptr)
        : QObject(parent),
          server(new QTcpServer(this))
    {
        connect(server, &QTcpServer::newConnection, this, [this]()
        {
            while (QTcpSocket *socket = server->nextPendingConnection())
            {
                ++connectionCount;
                handleSocket(socket);
            }
        });
    }

    bool listen()
    {
        return server->listen(QHostAddress::LocalHost, 0);
    }

    quint16 port() const
    {
        return server->serverPort();
    }

    int connectionCount = 0;

private:
    void handleSocket(QTcpSocket *socket)
    {
        socket->setParent(this);
        auto *stage = new int(0);
        auto *buffer = new QByteArray();

        connect(socket, &QTcpSocket::readyRead, this, [socket, stage, buffer]()
        {
            buffer->append(socket->readAll());
            if (*stage == 0 && buffer->size() >= 3)
            {
                const auto nMethods = static_cast<quint8>(buffer->at(1));
                if (buffer->size() < 2 + nMethods)
                {
                    return;
                }
                buffer->remove(0, 2 + nMethods);
                socket->write(QByteArray::fromHex("0500"));
                *stage = 1;
            }
            if (*stage == 1 && buffer->size() >= 4)
            {
                const auto atyp = static_cast<quint8>(buffer->at(3));
                qsizetype reqLen = 0;
                if (atyp == 0x01)
                {
                    reqLen = 10;
                }
                else if (atyp == 0x03 && buffer->size() >= 5)
                {
                    reqLen = 5 + static_cast<quint8>(buffer->at(4)) + 2;
                }
                else if (atyp == 0x04)
                {
                    reqLen = 22;
                }
                if (reqLen == 0 || buffer->size() < reqLen)
                {
                    return;
                }
                buffer->remove(0, reqLen);
                socket->write(QByteArray::fromHex("05000001000000000000"));
                *stage = 2;
            }
            if (*stage == 2 && !buffer->isEmpty())
            {
                socket->write("ECHO:" + *buffer);
                buffer->clear();
            }
        });

        connect(socket, &QTcpSocket::disconnected, socket, [socket, stage, buffer]()
        {
            delete stage;
            delete buffer;
            socket->deleteLater();
        });
    }

    QTcpServer *server = nullptr;
};

bool testHelpers()
{
    if (!Socks5HealthProxy::isHealthCheckDomain(QStringLiteral("xtrust.health.invalid"))
        || !Socks5HealthProxy::isHealthCheckDomain(QStringLiteral("  XTRUST.HEALTH.INVALID. "))
        || Socks5HealthProxy::isHealthCheckDomain(QStringLiteral("example.com"))
        || Socks5HealthProxy::isHealthCheckDomain(QStringLiteral("sub.xtrust.health.invalid")))
    {
        qCritical() << "isHealthCheckDomain failed";
        return false;
    }

    QHostAddress host;
    quint16 port = 0;
    if (!Socks5HealthProxy::parseBindAddress(QStringLiteral("127.0.0.1:11080"), host, port)
        || host != QHostAddress::LocalHost || port != 11080)
    {
        qCritical() << "parseBindAddress failed for 127.0.0.1:11080";
        return false;
    }
    if (!Socks5HealthProxy::parseBindAddress(QStringLiteral(":11082"), host, port)
        || host != QHostAddress::AnyIPv4 || port != 11082)
    {
        qCritical() << "parseBindAddress failed for :11082";
        return false;
    }
    if (!Socks5HealthProxy::parseBindAddress(QStringLiteral("11084"), host, port)
        || host != QHostAddress::LocalHost || port != 11084)
    {
        qCritical() << "parseBindAddress failed for bare port";
        return false;
    }
    if (!Socks5HealthProxy::parseBindAddress(QStringLiteral("[::1]:11086"), host, port)
        || host != QHostAddress::LocalHostIPv6 || port != 11086)
    {
        qCritical() << "parseBindAddress failed for IPv6";
        return false;
    }
    return true;
}

bool testHealthProbeHealthyAndUnhealthy()
{
    MockUpstreamSocksServer upstream;
    if (!upstream.listen())
    {
        qCritical() << "mock upstream failed to listen";
        return false;
    }

    Socks5HealthProxy proxy;
    if (!proxy.start(QHostAddress::LocalHost, 0, upstream.port()))
    {
        qCritical() << "proxy failed to start:" << proxy.errorString();
        return false;
    }

    // 1. When unhealthy, SOCKS5 CONNECT to xtrust.health.invalid must be refused (0x05)
    {
        QTcpSocket client;
        client.connectToHost(QHostAddress::LocalHost, proxy.serverPort());
        if (!waitForCondition([&]() { return client.state() == QAbstractSocket::ConnectedState; }))
        {
            qCritical() << "client failed to connect (unhealthy case)";
            return false;
        }

        client.write(QByteArray::fromHex("050100"));
        QByteArray reply;
        if (!waitForCondition([&]() {
                reply.append(client.readAll());
                return reply.size() >= 2;
            })
            || reply.left(2) != QByteArray::fromHex("0500"))
        {
            qCritical() << "greeting failed in unhealthy case:" << reply.toHex();
            return false;
        }

        reply.clear();
        client.write(buildDomainConnectRequest("xtrust.health.invalid", 80));
        if (!waitForCondition([&]() {
                reply.append(client.readAll());
                return reply.size() >= 10;
            })
            || static_cast<quint8>(reply.at(1)) != 0x05)
        {
            qCritical() << "expected SOCKS5 connection refused (0x05), got:" << reply.toHex();
            return false;
        }
    }

    if (upstream.connectionCount != 0)
    {
        qCritical() << "health probe leaked to upstream when unhealthy";
        return false;
    }

    // 2. When healthy, SOCKS5 CONNECT + HTTP GET returns 204 No Content locally with 0 upstream hits
    proxy.setHealthy(true);
    {
        QTcpSocket client;
        client.connectToHost(QHostAddress::LocalHost, proxy.serverPort());
        if (!waitForCondition([&]() { return client.state() == QAbstractSocket::ConnectedState; }))
        {
            qCritical() << "client failed to connect (healthy case)";
            return false;
        }

        client.write(QByteArray::fromHex("050100"));
        QByteArray reply;
        if (!waitForCondition([&]() {
                reply.append(client.readAll());
                return reply.size() >= 2;
            })
            || reply.left(2) != QByteArray::fromHex("0500"))
        {
            qCritical() << "greeting failed in healthy case:" << reply.toHex();
            return false;
        }

        reply.clear();
        client.write(buildDomainConnectRequest("XTRUST.HEALTH.INVALID.", 80));
        if (!waitForCondition([&]() {
                reply.append(client.readAll());
                return reply.size() >= 10;
            })
            || static_cast<quint8>(reply.at(1)) != 0x00)
        {
            qCritical() << "expected SOCKS5 success (0x00), got:" << reply.toHex();
            return false;
        }

        reply.remove(0, 10);
        client.write("HEAD / HTTP/1.1\r\nHost: xtrust.health.invalid\r\n\r\n");
        if (!waitForCondition([&]() {
                reply.append(client.readAll());
                return reply.contains("\r\n\r\n");
            })
            || !reply.startsWith("HTTP/1.1 204 No Content\r\n"))
        {
            qCritical() << "expected HTTP/1.1 204 No Content, got:" << reply;
            return false;
        }
    }

    if (upstream.connectionCount != 0)
    {
        qCritical() << "health probe leaked to upstream when healthy";
        return false;
    }

    // 3. Normal target relays cleanly through upstream
    {
        QTcpSocket client;
        client.connectToHost(QHostAddress::LocalHost, proxy.serverPort());
        if (!waitForCondition([&]() { return client.state() == QAbstractSocket::ConnectedState; }))
        {
            qCritical() << "client failed to connect (relay case)";
            return false;
        }

        client.write(QByteArray::fromHex("050100"));
        QByteArray reply;
        if (!waitForCondition([&]() {
                reply.append(client.readAll());
                return reply.size() >= 2;
            })
            || reply.left(2) != QByteArray::fromHex("0500"))
        {
            qCritical() << "greeting failed in relay case";
            return false;
        }

        reply.clear();
        client.write(buildDomainConnectRequest("example.com", 80));
        if (!waitForCondition([&]() {
                reply.append(client.readAll());
                return reply.size() >= 10;
            })
            || static_cast<quint8>(reply.at(1)) != 0x00)
        {
            qCritical() << "relay CONNECT failed:" << reply.toHex();
            return false;
        }

        reply.remove(0, 10);
        client.write("PING_TUNNEL");
        if (!waitForCondition([&]() {
                reply.append(client.readAll());
                return reply.contains("ECHO:PING_TUNNEL");
            }))
        {
            qCritical() << "relay payload failed:" << reply;
            return false;
        }
    }

    if (upstream.connectionCount != 1)
    {
        qCritical() << "expected exactly 1 upstream connection, got:" << upstream.connectionCount;
        return false;
    }

    // 4. Stopping proxy closes listening socket immediately
    const quint16 port = proxy.serverPort();
    proxy.stop();
    if (proxy.isListening())
    {
        qCritical() << "proxy still listening after stop()";
        return false;
    }

    QTcpSocket probeAfterStop;
    probeAfterStop.connectToHost(QHostAddress::LocalHost, port);
    if (waitForCondition([&]() { return probeAfterStop.state() == QAbstractSocket::ConnectedState; }, 200))
    {
        qCritical() << "connection succeeded after proxy stop()";
        return false;
    }

    return true;
}
} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    return (testHelpers() && testHealthProbeHealthyAndUnhealthy()) ? 0 : 1;
}
