#ifndef SOCKS5HEALTHPROXY_H
#define SOCKS5HEALTHPROXY_H

#include <QHostAddress>
#include <QObject>
#include <QString>

class QTcpServer;

class Socks5HealthProxy : public QObject
{
    Q_OBJECT

public:
    static constexpr const char *HealthCheckDomain = "xtrust.health.invalid";

    explicit Socks5HealthProxy(QObject *parent = nullptr);
    ~Socks5HealthProxy() override;

    static bool isHealthCheckDomain(const QString &domain);
    static bool parseBindAddress(
        const QString &bindAddress,
        QHostAddress &host,
        quint16 &port
    );

    bool start(
        const QHostAddress &listenHost,
        quint16 listenPort,
        quint16 upstreamPort
    );
    void stop();

    void setHealthy(bool healthy);
    bool isHealthy() const;

    bool isListening() const;
    quint16 serverPort() const;
    QString errorString() const;

private:
    void handleNewConnection();

    QTcpServer *server = nullptr;
    quint16 upstreamSocksPort = 0;
    bool healthy = false;
    QString lastError;
};

#endif // SOCKS5HEALTHPROXY_H
