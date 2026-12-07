#include "infrastructure/network/socks5healthproxy.h"

#include <QAbstractSocket>
#include <QByteArray>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

namespace
{
constexpr qint64 MaxRelayBufferBytes = 1024 * 1024;
constexpr qsizetype MaxControlBufferBytes = 16 * 1024;
constexpr int HealthProbeIdleTimeoutMs = 5000;
constexpr int HandshakeTimeoutMs = 15000;

QByteArray socks5Reply(quint8 replyCode)
{
    return QByteArray::fromHex("05000001000000000000")
        .replace(1, 1, QByteArray(1, static_cast<char>(replyCode)));
}

class ClientBridge : public QObject
{
public:
    enum class Stage
    {
        Greeting,
        Request,
        HealthHttp,
        UpstreamConnecting,
        UpstreamGreeting,
        Relaying,
        Closing
    };

    ClientBridge(
        QTcpSocket *clientSocket,
        quint16 upstreamPort,
        Socks5HealthProxy *owner
    )
        : QObject(owner),
          client(clientSocket),
          upstreamPort(upstreamPort),
          owner(owner)
    {
        client->setParent(this);
        client->setReadBufferSize(256 * 1024);
        client->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        client->setSocketOption(QAbstractSocket::KeepAliveOption, 1);

        idleTimer.setSingleShot(true);
        connect(&idleTimer, &QTimer::timeout, this, &ClientBridge::abortAndClose);
        idleTimer.start(HandshakeTimeoutMs);

        connect(client, &QTcpSocket::readyRead, this, &ClientBridge::onClientReadyRead);
        connect(client, &QTcpSocket::bytesWritten, this, &ClientBridge::onClientBytesWritten);
        connect(client, &QTcpSocket::disconnected, this, &ClientBridge::onClientDisconnected);
        connect(client, &QTcpSocket::errorOccurred, this, &ClientBridge::onClientError);
    }

    void forceClose()
    {
        stage = Stage::Closing;
        idleTimer.stop();
        if (upstream != nullptr)
        {
            upstream->abort();
        }
        if (client != nullptr)
        {
            client->abort();
        }
        deleteLater();
    }

private:
    void closeGracefully()
    {
        if (stage == Stage::Closing)
        {
            scheduleDeleteIfClosed();
            return;
        }
        stage = Stage::Closing;
        idleTimer.start(1000);
        if (upstream != nullptr && upstream->state() != QAbstractSocket::UnconnectedState)
        {
            upstream->disconnectFromHost();
        }
        if (client != nullptr && client->state() != QAbstractSocket::UnconnectedState)
        {
            client->disconnectFromHost();
        }
        scheduleDeleteIfClosed();
    }

    void scheduleDeleteIfClosed()
    {
        const bool clientClosed =
            client == nullptr || client->state() == QAbstractSocket::UnconnectedState;
        const bool upstreamClosed =
            upstream == nullptr || upstream->state() == QAbstractSocket::UnconnectedState;
        if (clientClosed && upstreamClosed)
        {
            idleTimer.stop();
            deleteLater();
        }
    }

    void abortAndClose()
    {
        forceClose();
    }

    void sendErrorAndClose(quint8 replyCode)
    {
        if (client != nullptr && client->state() == QAbstractSocket::ConnectedState)
        {
            client->write(socks5Reply(replyCode));
            client->flush();
        }
        closeGracefully();
    }

    void onClientReadyRead()
    {
        if (client == nullptr || stage == Stage::Closing)
        {
            return;
        }

        if (stage == Stage::Relaying)
        {
            pumpClientToUpstream();
            return;
        }

        const QByteArray chunk = client->readAll();
        if (chunk.isEmpty())
        {
            return;
        }

        if (stage == Stage::UpstreamConnecting || stage == Stage::UpstreamGreeting)
        {
            if (clientBuffer.size() + chunk.size() > MaxRelayBufferBytes)
            {
                abortAndClose();
                return;
            }
            clientBuffer.append(chunk);
            return;
        }

        if (clientBuffer.size() + chunk.size() > MaxControlBufferBytes)
        {
            abortAndClose();
            return;
        }
        clientBuffer.append(chunk);
        processControlBuffer();
    }

    void processControlBuffer()
    {
        while (stage != Stage::Closing)
        {
            if (stage == Stage::Greeting)
            {
                if (clientBuffer.size() < 2)
                {
                    return;
                }
                const auto version = static_cast<quint8>(clientBuffer.at(0));
                const auto nMethods = static_cast<quint8>(clientBuffer.at(1));
                if (version != 0x05 || nMethods == 0)
                {
                    abortAndClose();
                    return;
                }
                if (clientBuffer.size() < 2 + nMethods)
                {
                    return;
                }

                bool supportsNoAuth = false;
                for (int i = 0; i < nMethods; ++i)
                {
                    if (static_cast<quint8>(clientBuffer.at(2 + i)) == 0x00)
                    {
                        supportsNoAuth = true;
                        break;
                    }
                }
                clientBuffer.remove(0, 2 + nMethods);

                if (!supportsNoAuth)
                {
                    client->write(QByteArray::fromHex("05FF"));
                    client->flush();
                    closeGracefully();
                    return;
                }

                client->write(QByteArray::fromHex("0500"));
                stage = Stage::Request;
                continue;
            }

            if (stage == Stage::Request)
            {
                if (clientBuffer.size() < 4)
                {
                    return;
                }
                const auto version = static_cast<quint8>(clientBuffer.at(0));
                const auto command = static_cast<quint8>(clientBuffer.at(1));
                const auto atyp = static_cast<quint8>(clientBuffer.at(3));
                if (version != 0x05)
                {
                    abortAndClose();
                    return;
                }

                qsizetype requestLength = 0;
                QString domain;
                if (atyp == 0x01)
                {
                    requestLength = 10;
                }
                else if (atyp == 0x03)
                {
                    if (clientBuffer.size() < 5)
                    {
                        return;
                    }
                    const auto domainLength = static_cast<quint8>(clientBuffer.at(4));
                    requestLength = 5 + domainLength + 2;
                    if (clientBuffer.size() < requestLength)
                    {
                        return;
                    }
                    domain = QString::fromUtf8(clientBuffer.mid(5, domainLength));
                }
                else if (atyp == 0x04)
                {
                    requestLength = 22;
                }
                else
                {
                    sendErrorAndClose(0x08);
                    return;
                }

                if (clientBuffer.size() < requestLength)
                {
                    return;
                }

                rawSocksRequest = clientBuffer.left(requestLength);
                clientBuffer.remove(0, requestLength);

                if (command == 0x01
                    && atyp == 0x03
                    && Socks5HealthProxy::isHealthCheckDomain(domain))
                {
                    handleVirtualHealthCheck();
                    if (stage != Stage::HealthHttp)
                    {
                        return;
                    }
                    continue;
                }

                connectUpstream();
                return;
            }

            if (stage == Stage::HealthHttp)
            {
                if (clientBuffer.isEmpty())
                {
                    return;
                }
                if (static_cast<quint8>(clientBuffer.at(0)) == 0x16)
                {
                    abortAndClose();
                    return;
                }
                if (clientBuffer.contains("\r\n\r\n") || clientBuffer.contains("\n\n"))
                {
                    idleTimer.stop();
                    static const QByteArray kHealthResponse(
                        "HTTP/1.1 204 No Content\r\n"
                        "Content-Length: 0\r\n"
                        "Connection: close\r\n"
                        "\r\n"
                    );
                    client->write(kHealthResponse);
                    client->flush();
                    closeGracefully();
                    return;
                }
                return;
            }

            return;
        }
    }

    void handleVirtualHealthCheck()
    {
        if (owner.isNull() || !owner->isHealthy())
        {
            sendErrorAndClose(0x05);
            return;
        }

        client->write(socks5Reply(0x00));
        client->flush();
        stage = Stage::HealthHttp;
        idleTimer.start(HealthProbeIdleTimeoutMs);
    }

    void connectUpstream()
    {
        if (upstreamPort == 0)
        {
            sendErrorAndClose(0x05);
            return;
        }

        stage = Stage::UpstreamConnecting;
        upstream = new QTcpSocket(this);
        upstream->setReadBufferSize(256 * 1024);
        upstream->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        upstream->setSocketOption(QAbstractSocket::KeepAliveOption, 1);

        connect(upstream, &QTcpSocket::connected, this, &ClientBridge::onUpstreamConnected);
        connect(upstream, &QTcpSocket::readyRead, this, &ClientBridge::onUpstreamReadyRead);
        connect(upstream, &QTcpSocket::bytesWritten, this, &ClientBridge::onUpstreamBytesWritten);
        connect(upstream, &QTcpSocket::disconnected, this, &ClientBridge::onUpstreamDisconnected);
        connect(upstream, &QTcpSocket::errorOccurred, this, &ClientBridge::onUpstreamError);

        upstream->connectToHost(QHostAddress::LocalHost, upstreamPort);
    }

    void onUpstreamConnected()
    {
        if (stage != Stage::UpstreamConnecting || upstream == nullptr)
        {
            return;
        }
        stage = Stage::UpstreamGreeting;
        upstream->write(QByteArray::fromHex("050100"));
    }

    void onUpstreamReadyRead()
    {
        if (upstream == nullptr || stage == Stage::Closing)
        {
            return;
        }

        if (stage == Stage::Relaying)
        {
            pumpUpstreamToClient();
            return;
        }

        if (stage != Stage::UpstreamGreeting)
        {
            return;
        }

        const QByteArray chunk = upstream->readAll();
        if (chunk.isEmpty())
        {
            return;
        }
        if (upstreamGreetingBuffer.size() + chunk.size() > MaxControlBufferBytes)
        {
            sendErrorAndClose(0x01);
            return;
        }
        upstreamGreetingBuffer.append(chunk);
        if (upstreamGreetingBuffer.size() < 2)
        {
            return;
        }

        const auto version = static_cast<quint8>(upstreamGreetingBuffer.at(0));
        const auto method = static_cast<quint8>(upstreamGreetingBuffer.at(1));
        if (version != 0x05 || method != 0x00)
        {
            sendErrorAndClose(0x01);
            return;
        }

        const QByteArray trailingUpstream = upstreamGreetingBuffer.mid(2);
        upstreamGreetingBuffer.clear();

        stage = Stage::Relaying;
        idleTimer.stop();
        upstream->write(rawSocksRequest);
        rawSocksRequest.clear();

        if (!clientBuffer.isEmpty())
        {
            upstream->write(clientBuffer);
            clientBuffer.clear();
        }
        if (!trailingUpstream.isEmpty() && client != nullptr)
        {
            client->write(trailingUpstream);
        }
        pumpClientToUpstream();
        pumpUpstreamToClient();
    }

    void pumpClientToUpstream()
    {
        if (client == nullptr || upstream == nullptr || stage != Stage::Relaying)
        {
            return;
        }
        while (client->bytesAvailable() > 0 && upstream->bytesToWrite() <= MaxRelayBufferBytes)
        {
            const QByteArray data = client->read(64 * 1024);
            if (data.isEmpty())
            {
                break;
            }
            upstream->write(data);
        }
    }

    void pumpUpstreamToClient()
    {
        if (client == nullptr || upstream == nullptr || stage != Stage::Relaying)
        {
            return;
        }
        while (upstream->bytesAvailable() > 0 && client->bytesToWrite() <= MaxRelayBufferBytes)
        {
            const QByteArray data = upstream->read(64 * 1024);
            if (data.isEmpty())
            {
                break;
            }
            client->write(data);
        }
    }

    void onClientBytesWritten(qint64)
    {
        if (stage == Stage::Relaying)
        {
            pumpUpstreamToClient();
        }
    }

    void onUpstreamBytesWritten(qint64)
    {
        if (stage == Stage::Relaying)
        {
            pumpClientToUpstream();
        }
    }

    void onClientDisconnected()
    {
        if (stage == Stage::Closing)
        {
            scheduleDeleteIfClosed();
            return;
        }
        if (stage == Stage::Relaying && upstream != nullptr)
        {
            pumpClientToUpstream();
        }
        closeGracefully();
    }

    void onUpstreamDisconnected()
    {
        if (stage == Stage::Closing)
        {
            scheduleDeleteIfClosed();
            return;
        }
        if (stage == Stage::UpstreamConnecting || stage == Stage::UpstreamGreeting)
        {
            sendErrorAndClose(0x05);
            return;
        }
        if (stage == Stage::Relaying && client != nullptr)
        {
            pumpUpstreamToClient();
        }
        closeGracefully();
    }

    void onClientError(QAbstractSocket::SocketError socketError)
    {
        if (socketError == QAbstractSocket::RemoteHostClosedError)
        {
            return;
        }
        abortAndClose();
    }

    void onUpstreamError(QAbstractSocket::SocketError socketError)
    {
        if (socketError == QAbstractSocket::RemoteHostClosedError)
        {
            return;
        }
        if (stage == Stage::UpstreamConnecting || stage == Stage::UpstreamGreeting)
        {
            sendErrorAndClose(0x05);
            return;
        }
        abortAndClose();
    }

    QTcpSocket *client = nullptr;
    QTcpSocket *upstream = nullptr;
    quint16 upstreamPort = 0;
    QPointer<Socks5HealthProxy> owner;
    Stage stage = Stage::Greeting;
    QByteArray clientBuffer;
    QByteArray rawSocksRequest;
    QByteArray upstreamGreetingBuffer;
    QTimer idleTimer;
};
} // namespace

Socks5HealthProxy::Socks5HealthProxy(QObject *parent)
    : QObject(parent),
      server(new QTcpServer(this))
{
    connect(server, &QTcpServer::newConnection,
            this, &Socks5HealthProxy::handleNewConnection);
}

Socks5HealthProxy::~Socks5HealthProxy()
{
    stop();
}

bool Socks5HealthProxy::isHealthCheckDomain(const QString &domain)
{
    QString normalized = domain.trimmed().toLower();
    while (normalized.endsWith('.'))
    {
        normalized.chop(1);
    }
    return normalized == QLatin1String(HealthCheckDomain);
}

bool Socks5HealthProxy::parseBindAddress(
    const QString &bindAddress,
    QHostAddress &host,
    quint16 &port
)
{
    const QString trimmed = bindAddress.trimmed();
    if (trimmed.isEmpty())
    {
        return false;
    }

    auto parsePort = [](const QString &portText) -> quint16
    {
        bool ok = false;
        const int value = portText.trimmed().toInt(&ok);
        return (ok && value >= 1 && value <= 65535) ? static_cast<quint16>(value) : 0;
    };

    if (trimmed.startsWith('['))
    {
        const qsizetype closeBracket = trimmed.indexOf(']');
        if (closeBracket < 0
            || closeBracket + 1 >= trimmed.size()
            || trimmed.at(closeBracket + 1) != ':')
        {
            return false;
        }
        const QString hostPart = trimmed.mid(1, closeBracket - 1).trimmed();
        const quint16 parsedPort = parsePort(trimmed.mid(closeBracket + 2));
        if (parsedPort == 0)
        {
            return false;
        }
        QHostAddress parsedHost;
        if (!parsedHost.setAddress(hostPart))
        {
            return false;
        }
        host = parsedHost;
        port = parsedPort;
        return true;
    }

    const qsizetype colonCount = trimmed.count(':');
    if (colonCount == 0)
    {
        const quint16 parsedPort = parsePort(trimmed);
        if (parsedPort == 0)
        {
            return false;
        }
        host = QHostAddress::LocalHost;
        port = parsedPort;
        return true;
    }

    if (colonCount == 1)
    {
        const qsizetype colonIndex = trimmed.indexOf(':');
        const QString hostPart = trimmed.left(colonIndex).trimmed();
        const quint16 parsedPort = parsePort(trimmed.mid(colonIndex + 1));
        if (parsedPort == 0)
        {
            return false;
        }
        if (hostPart.isEmpty())
        {
            host = QHostAddress::AnyIPv4;
            port = parsedPort;
            return true;
        }
        QHostAddress parsedHost;
        if (!parsedHost.setAddress(hostPart))
        {
            return false;
        }
        host = parsedHost;
        port = parsedPort;
        return true;
    }

    return false;
}

bool Socks5HealthProxy::start(
    const QHostAddress &listenHost,
    quint16 listenPort,
    quint16 upstreamPort
)
{
    stop();
    if (upstreamPort == 0)
    {
        lastError = QStringLiteral("Invalid upstream SOCKS5 port.");
        return false;
    }

    if (!server->listen(listenHost, listenPort))
    {
        lastError = server->errorString();
        return false;
    }

    upstreamSocksPort = upstreamPort;
    lastError.clear();
    return true;
}

void Socks5HealthProxy::stop()
{
    healthy = false;
    upstreamSocksPort = 0;

    if (server->isListening())
    {
        server->close();
    }

    const QObjectList directChildren = children();
    for (QObject *child : directChildren)
    {
        if (auto *bridge = dynamic_cast<ClientBridge *>(child))
        {
            bridge->forceClose();
        }
    }
}

void Socks5HealthProxy::setHealthy(bool value)
{
    healthy = value;
}

bool Socks5HealthProxy::isHealthy() const
{
    return healthy;
}

bool Socks5HealthProxy::isListening() const
{
    return server->isListening();
}

quint16 Socks5HealthProxy::serverPort() const
{
    return server->serverPort();
}

QString Socks5HealthProxy::errorString() const
{
    return lastError;
}

void Socks5HealthProxy::handleNewConnection()
{
    while (QTcpSocket *client = server->nextPendingConnection())
    {
        new ClientBridge(client, upstreamSocksPort, this);
    }
}
