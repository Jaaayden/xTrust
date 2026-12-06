#include "mainwindowcoordinator.h"

#include <memory>

#include "application/connectionmanager.h"
#include "application/profileservice.h"
#include "application/systemproxysession.h"
#include "infrastructure/coreprocess/zjuconnectprocess.h"
#include "infrastructure/platform/platformsystemproxybackend.h"
#include "infrastructure/settings/profilemanager.h"
#include "infrastructure/update/updatechecker.h"
#include "presentation/coordinators/authdialogcoordinator.h"

MainWindowCoordinator::MainWindowCoordinator(
    QWidget *parentWidget,
    const QString &overrideConfigPath,
    QObject *parent
)
    : QObject(parent),
      profileService(new ProfileService(
          std::make_unique<ProfileManager>(),
          overrideConfigPath,
          this
      )),
      connectionManager(new ConnectionManager(
          []() { return new ZjuConnectProcess(); },
          this
      )),
      systemProxySession(new SystemProxySession(
          std::make_unique<PlatformSystemProxyBackend>(),
          this
      )),
      updateChecker(new UpdateChecker(this)),
      authenticationCoordinator(new AuthDialogCoordinator(
          parentWidget,
          [this](const QString &profileId)
          {
              return profileService->settingsFor(profileId);
          },
          [this](const QString &profileId)
          {
              return profileService->displayName(profileId);
          },
          [this](const QString &profileId)
          {
              return connectionManager->isActive(profileId);
          },
          this
      ))
{
    connect(
        connectionManager,
        &ConnectionManager::askSudoPass,
        authenticationCoordinator,
        &AuthDialogCoordinator::requestSudoPassword
    );
    connect(
        connectionManager,
        &ConnectionManager::graphCaptcha,
        authenticationCoordinator,
        &AuthDialogCoordinator::requestGraphCaptcha
    );
    connect(
        connectionManager,
        &ConnectionManager::smsCode,
        authenticationCoordinator,
        &AuthDialogCoordinator::requestSmsCode
    );
    connect(
        connectionManager,
        &ConnectionManager::totpCode,
        authenticationCoordinator,
        &AuthDialogCoordinator::requestTotpCode
    );
    connect(
        connectionManager,
        &ConnectionManager::randCode,
        authenticationCoordinator,
        [this](const QString &profileId)
        {
            authenticationCoordinator->requestSmsCode(profileId, false);
        }
    );
    connect(
        connectionManager,
        &ConnectionManager::radiusCode,
        authenticationCoordinator,
        &AuthDialogCoordinator::requestRadiusCode
    );
    connect(
        connectionManager,
        &ConnectionManager::ssoAuth,
        authenticationCoordinator,
        &AuthDialogCoordinator::requestSsoLogin
    );
    connect(
        authenticationCoordinator,
        &AuthDialogCoordinator::sudoPasswordSubmitted,
        connectionManager,
        &ConnectionManager::submitSudoPassword
    );
    connect(
        authenticationCoordinator,
        &AuthDialogCoordinator::interactiveInputSubmitted,
        connectionManager,
        &ConnectionManager::submitInput
    );
    connect(
        authenticationCoordinator,
        &AuthDialogCoordinator::interactiveInputCancelled,
        connectionManager,
        &ConnectionManager::cancelInteractiveInput
    );

    connect(
        systemProxySession,
        &SystemProxySession::enabledChanged,
        this,
        [this](bool enabled)
        {
            if (!enabled && proxyOwnerProfileId.has_value())
            {
                proxyOwnerProfileId.reset();
                emit systemProxyOwnerChanged(proxyOwnerProfileId);
            }
        }
    );
    connect(
        systemProxySession,
        &SystemProxySession::operationFinished,
        this,
        [this](bool enabled)
        {
            if (enabled
                && (!proxyOwnerProfileId.has_value()
                    || !connectionManager->isActive(*proxyOwnerProfileId)))
            {
                systemProxySession->disable();
            }
        }
    );
    connect(
        connectionManager,
        &ConnectionManager::finished,
        this,
        [this](const QString &profileId, ZJU_ERROR)
        {
            if (systemProxySession->isEnabled()
                && proxyOwnerProfileId.has_value()
                && *proxyOwnerProfileId == profileId)
            {
                systemProxySession->disable();
            }
        }
    );
}

ProfileService *MainWindowCoordinator::profiles() const
{
    return profileService;
}

ConnectionManager *MainWindowCoordinator::connections() const
{
    return connectionManager;
}

SystemProxySession *MainWindowCoordinator::systemProxy() const
{
    return systemProxySession;
}

UpdateChecker *MainWindowCoordinator::updates() const
{
    return updateChecker;
}

AuthDialogCoordinator *MainWindowCoordinator::authenticationDialogs() const
{
    return authenticationCoordinator;
}

std::optional<QString> MainWindowCoordinator::systemProxyOwnerProfileId() const
{
    return proxyOwnerProfileId;
}

void MainWindowCoordinator::setSystemProxyOwnerProfileId(
    const std::optional<QString> &profileId
)
{
    if (proxyOwnerProfileId == profileId)
    {
        return;
    }
    proxyOwnerProfileId = profileId;
    emit systemProxyOwnerChanged(proxyOwnerProfileId);
}

void MainWindowCoordinator::prepareForShutdown()
{
    systemProxySession->clearBeforeShutdown();
}
