#ifndef CONNECTIONSESSIONSTATE_H
#define CONNECTIONSESSIONSTATE_H

#include "connectionerror.h"

enum class ConnectionState
{
    Disconnected,
    Starting,
    Running,
    Degraded,
    Stopping,
    Reconnecting,
    Interrupted,
    Failed,
};

struct ReconnectPolicy
{
    bool enabled = false;
    int delayMs = 1000;
};

enum class ProcessFinishAction
{
    Complete,
    Reconnect,
};

class ConnectionSessionState
{
public:
    ConnectionState state() const;
    CoreError error() const;
    bool isActive() const;
    bool wantsConnection() const;
    int reconnectDelayMs() const;

    bool requestStart(const ReconnectPolicy &policy);
    void connectionEstablished();
    bool setTunnelHealthy(bool healthy);
    void recordError(CoreError error);
    bool requestStop();
    ProcessFinishAction processFinished();
    void beginReconnect();

private:
    static bool isReconnectable(CoreError error);

    ConnectionState currentState = ConnectionState::Disconnected;
    CoreError currentError = CoreError::NONE;
    ReconnectPolicy reconnectPolicy;
    bool desiredConnected = false;
};

#endif // CONNECTIONSESSIONSTATE_H
