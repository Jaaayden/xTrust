#include "connectionuicontroller.h"

#include <QApplication>
#include <QCheckBox>
#include <QMessageBox>
#include <QSettings>
#include <QWidget>

#include <utility>

#include "application/applicationlogger.h"
#include "application/connectionmanager.h"
#include "application/profileservice.h"
#include "application/systemproxysession.h"
#include "core/connectionconflict.h"
#include "infrastructure/coreprocess/coreexecutable.h"
#include "infrastructure/platform/privileges.h"
#include "infrastructure/settings/profilemanager.h"
#include "infrastructure/settings/settingsprofileloader.h"
#include "presentation/coordinators/authdialogcoordinator.h"

ConnectionUiController::ConnectionUiController(
    QWidget *parentWidget,
    ProfileService *profileService,
    ConnectionManager *connectionManager,
    SystemProxySession *systemProxySession,
    AuthDialogCoordinator *authenticationDialogs,
    ApplicationLogger *applicationLogger,
    ProxyOwnerGetter proxyOwnerGetter,
    ProxyOwnerSetter proxyOwnerSetter,
    NotificationHandler notificationHandler,
    QObject *parent
)
    : QObject(parent),
      parentWidget(parentWidget),
      profileService(profileService),
      connectionManager(connectionManager),
      systemProxySession(systemProxySession),
      authenticationDialogs(authenticationDialogs),
      applicationLogger(applicationLogger),
      proxyOwnerGetter(std::move(proxyOwnerGetter)),
      proxyOwnerSetter(std::move(proxyOwnerSetter)),
      notificationHandler(std::move(notificationHandler))
{
    connect(
        connectionManager,
        &ConnectionManager::outputRead,
        this,
        [this](const QString &profileId, const QString &output)
        {
            this->applicationLogger->appendCoreOutput(
                profileId,
                displayName(profileId),
                output
            );
        }
    );
    connect(
        connectionManager,
        &ConnectionManager::savedSudoPasswordRejected,
        this,
        [this](const QString &profileId)
        {
            this->applicationLogger->appendProfileInfo(
                profileId,
                displayName(profileId),
                QStringLiteral("sudo 密码可能有误，不使用记住的密码")
            );
        }
    );
    connect(
        authenticationDialogs,
        &AuthDialogCoordinator::loginSubmitted,
        this,
        [this](
            const QString &profileId,
            const QString &username,
            const QString &password,
            bool saveDetails
        )
        {
            QSettings *settings = this->profileService->settingsFor(profileId);
            if (settings == nullptr)
            {
                return;
            }
            if (saveDetails)
            {
                settings->setValue("Credential/Username", username);
                settings->setValue(
                    "Credential/Password",
                    QString(password.toUtf8().toBase64())
                );
                settings->sync();
            }
            startConnection(profileId, username, password);
        }
    );
    connect(
        authenticationDialogs,
        &AuthDialogCoordinator::phoneNumberSubmitted,
        this,
        [this](
            const QString &profileId,
            const QString &countryCode,
            const QString &phoneNumber,
            bool saveDetails
        )
        {
            QSettings *settings = this->profileService->settingsFor(profileId);
            if (settings == nullptr)
            {
                return;
            }
            if (saveDetails)
            {
                settings->setValue("VPN/PhoneCountryCode", countryCode);
                settings->setValue("VPN/PhoneNumber", phoneNumber);
                settings->sync();
            }

            const QString username =
                settings->value("Credential/Username", "").toString();
            const QString password = QByteArray::fromBase64(
                settings->value("Credential/Password", "").toString().toUtf8()
            );
            startConnection(
                profileId,
                username,
                password,
                countryCode + "-" + phoneNumber
            );
        }
    );
    connect(
        connectionManager,
        &ConnectionManager::reconnectScheduled,
        this,
        [this](const QString &profileId, int)
        {
            this->applicationLogger->appendProfileInfo(
                profileId,
                displayName(profileId),
                QStringLiteral("正在尝试重新连接...")
            );
        }
    );
    connect(
        connectionManager,
        &ConnectionManager::tunnelHealthChanged,
        this,
        [this](const QString &profileId, bool healthy, const QString &reason)
        {
            const QString msg = healthy
                ? QStringLiteral("隧道连接已恢复正常")
                : (reason.isEmpty()
                    ? QStringLiteral("隧道连接异常，正在尝试自动恢复...")
                    : QStringLiteral("隧道连接异常（%1），正在尝试自动恢复...").arg(reason));
            this->applicationLogger->appendProfileInfo(
                profileId,
                displayName(profileId),
                msg
            );
        }
    );
    connect(
        connectionManager,
        &ConnectionManager::finished,
        this,
        [this](const QString &profileId, CoreError error)
        {
            this->authenticationDialogs->cancelPendingForProfile(profileId);
            const QString name = displayName(profileId);
            this->applicationLogger->appendProfileInfo(
                profileId,
                name,
                QStringLiteral("VPN 断开！")
            );
            if (error != CoreError::NONE)
            {
                const QString message = error == CoreError::AUTH_EXPIRED
                    ? QStringLiteral("配置「%1」登录会话已过期并断开，请重新连接。").arg(name)
                    : QStringLiteral("配置「%1」意外断开！").arg(name);
                this->notificationHandler(
                    QStringLiteral("VPN - ") + name,
                    message,
                    QSystemTrayIcon::MessageIcon::Warning
                );
            }
            if (this->connectionManager->state(profileId) != ConnectionState::Interrupted)
            {
                showConnectionError(name, error);
            }
        }
    );
}

QString ConnectionUiController::displayName(const QString &profileId) const
{
    return profileService->displayName(profileId);
}

void ConnectionUiController::toggleProfile(const QString &profileId)
{
    if (connectionManager->isActive(profileId))
    {
        disconnectProfile(profileId);
    }
    else
    {
        connectProfile(profileId);
    }
}

void ConnectionUiController::disconnectProfile(const QString &profileId)
{
    authenticationDialogs->cancelPendingForProfile(profileId);
    connectionManager->stopSession(profileId);
}

void ConnectionUiController::disconnectAll()
{
    for (const QString &profileId : connectionManager->activeProfileIds())
    {
        authenticationDialogs->cancelPendingForProfile(profileId);
    }
    connectionManager->stopAll();
}

void ConnectionUiController::connectProfile(const QString &profileId)
{
    if (connectionManager->isActive(profileId))
    {
        return;
    }

    QSettings *settings = profileService->settingsFor(profileId);
    if (settings == nullptr)
    {
        QMessageBox::critical(parentWidget, "错误", "无法读取配置文件。");
        return;
    }

    const QString name = displayName(profileId);

    if (settings->contains("VPN/ServerAddress") &&
        settings->value("VPN/ServerAddress").toString().trimmed().isEmpty())
    {
        QMessageBox::critical(
            parentWidget,
            "错误",
            QStringLiteral("配置「%1」的服务器地址不能为空。").arg(name)
        );
        return;
    }

    const QString username = settings->value("Credential/Username", "").toString();
    const QString password = QByteArray::fromBase64(
        settings->value("Credential/Password", "").toString().toUtf8()
    );
    const QString protocol =
        settings->value("VPN/Protocol", "atrust").toString();
    const QString authType =
        settings->value("VPN/AuthType", "psw").toString();
    const QString easyconnectAuthType = settings->value(
        "VPN/EasyConnectAuthType",
        settings->value("Credential/CertFile", "").toString().isEmpty()
            ? "password"
            : "certificate"
    ).toString();

    if (protocol == "easyconnect"
        && easyconnectAuthType == "certificate"
        && settings->value("Credential/CertFile", "").toString().isEmpty())
    {
        QMessageBox::information(
            parentWidget,
            "需要配置证书",
            QStringLiteral("配置「%1」选择了证书认证。\n请通过“配置引导”或“设置”选择证书文件。").arg(name)
        );
        return;
    }

    // Check port & TUN conflicts before prompting for credentials.
    const ConnectionProfile candidateProfile =
        SettingsProfileLoader::load(*settings, profileId, username, password);
    QList<ActiveSessionDescriptor> activeDescriptors;
    for (const QString &activeId : connectionManager->activeProfileIds())
    {
        if (QSettings *activeSettings = profileService->settingsFor(activeId))
        {
            activeDescriptors.append({
                activeId,
                displayName(activeId),
                SettingsProfileLoader::load(*activeSettings, activeId, {}, {})
            });
        }
    }
    const ConnectionConflict precheck = checkConnectionConflict(
        {profileId, name, candidateProfile},
        activeDescriptors
    );
    if (precheck.hasConflict())
    {
        QString detail;
        switch (precheck.kind)
        {
        case ConflictKind::SelfPortConflict:
            detail = QStringLiteral("配置「%1」的 %2 与 %3 使用了相同的本地端口 %4，请修改后再连接。")
                         .arg(name, precheck.service, precheck.otherService)
                         .arg(precheck.port);
            break;
        case ConflictKind::PortConflict:
            detail = QStringLiteral(
                "端口 %1（%2）已被正在运行的配置「%3」（%4）占用。\n\n"
                "请在配置「%5」的设置中修改端口后重试。"
            ).arg(precheck.port).arg(precheck.service, precheck.conflictingDisplayName, precheck.otherService, name);
            break;
        case ConflictKind::TunModeConflict:
            detail = QStringLiteral(
                "配置「%1」当前已启用 TUN 模式，同时连接多个 VPN 时最多只能有一个配置启用 TUN 模式。\n\n"
                "若需配合 Surge 等代理软件同时分流多个 VPN，请关闭各配置的 TUN 模式，仅使用 SOCKS5 代理。"
            ).arg(precheck.conflictingDisplayName);
            break;
        case ConflictKind::None:
            break;
        }
        QMessageBox::warning(parentWidget, "无法同时连接", detail);
        return;
    }

#if defined(Q_OS_WIN)
    if (settings->value("VPN/TUNMode").toBool() &&
        !Privileges::isElevated())
    {
        if (Privileges::relaunchElevated())
        {
            QApplication::quit();
        }
        else
        {
            QMessageBox::warning(
                parentWidget,
                "提升失败",
                "无法以管理员权限重新启动，请手动以管理员方式运行。"
            );
        }
        return;
    }
#endif

    const bool passwordLogin =
        (protocol == "atrust" && authType == "psw") ||
        (protocol == "easyconnect" && easyconnectAuthType != "certificate");
    if (protocol == "atrust" && authType == "smsCheckCode")
    {
        QString countryCode = settings
            ->value("VPN/PhoneCountryCode", "86")
            .toString()
            .trimmed();
        const QString phoneNumber = settings
            ->value("VPN/PhoneNumber", "")
            .toString()
            .trimmed();
        if (countryCode.isEmpty() || phoneNumber.isEmpty())
        {
            if (countryCode.isEmpty())
            {
                countryCode = "86";
            }
            authenticationDialogs->requestPhoneNumber(profileId, countryCode, phoneNumber);
            return;
        }
    }
    if (passwordLogin && (username.isEmpty() || password.isEmpty()))
    {
        authenticationDialogs->requestLogin(profileId, username, password);
        return;
    }
    startConnection(profileId, username, password);
}

void ConnectionUiController::toggleSystemProxy(const QString &profileId)
{
    if (systemProxySession->isBusy())
    {
        return;
    }

    if (!connectionManager->isActive(profileId))
    {
        QMessageBox::information(
            parentWidget,
            "无法设置系统代理",
            "请先连接该配置，再将其设为系统代理。"
        );
        return;
    }

    const std::optional<QString> currentOwner =
        proxyOwnerGetter ? proxyOwnerGetter() : std::nullopt;

    if (systemProxySession->isEnabled()
        && currentOwner.has_value()
        && *currentOwner == profileId)
    {
        systemProxySession->disable();
        return;
    }

    bool switchingOwnedProxy = false;
    if (systemProxySession->isEnabled()
        && currentOwner.has_value()
        && *currentOwner != profileId)
    {
        const QMessageBox::StandardButton choice = QMessageBox::question(
            parentWidget,
            "切换系统代理",
            QStringLiteral(
                "当前系统代理正指向配置「%1」。\n"
                "是否将其切换为配置「%2」？\n\n"
                "提示：系统全局代理同时只能指向一个 VPN。若使用 Surge 等工具分流，建议保持关闭系统代理。"
            ).arg(displayName(*currentOwner), displayName(profileId)),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No
        );
        if (choice != QMessageBox::Yes)
        {
            return;
        }
        switchingOwnedProxy = true;
    }

    enableSystemProxyFor(profileId, switchingOwnedProxy);
}

void ConnectionUiController::enableSystemProxyFor(
    const QString &profileId,
    bool skipExternalConflictPrompt
)
{
    if (systemProxySession->isBusy())
    {
        return;
    }

    QSettings *settings = profileService->settingsFor(profileId);
    if (settings == nullptr)
    {
        return;
    }

    const int httpPort = settings->value("VPN/HTTPPort").toInt();
    const int socksPort = settings->value("VPN/SOCKS5Port").toInt();
    const SystemProxyConfig proxyConfig{
        httpPort,
        socksPort,
        settings->value("Common/SystemProxyBypass").toString()
    };

    connect(
        systemProxySession,
        &SystemProxySession::conflictCheckFinished,
        this,
        [this, profileId, proxyConfig, httpPort, socksPort, skipExternalConflictPrompt](bool conflict)
        {
            if (!connectionManager->isActive(profileId))
            {
                return;
            }

            QSettings *currentSettings = profileService->settingsFor(profileId);
            if (currentSettings == nullptr)
            {
                return;
            }

            const bool suppressWarning =
                ProfileManager().suppressProxyOverrideWarningEnabled()
                || currentSettings->value(
                    "Common/SuppressProxyOverrideWarning",
                    false
                ).toBool();
            if (!skipExternalConflictPrompt && conflict && !suppressWarning)
            {
                QMessageBox messageBox(
                    QMessageBox::Warning,
                    "警告",
                    "当前已存在系统代理配置（可能是 Surge、Clash 或其它代理软件）\n"
                    "是否覆盖当前系统代理配置？",
                    QMessageBox::Yes | QMessageBox::No,
                    parentWidget
                );
                auto *dontShowCheckBox = new QCheckBox("不再提示");
                messageBox.setCheckBox(dontShowCheckBox);
                if (messageBox.exec() == QMessageBox::No)
                {
                    return;
                }
                if (dontShowCheckBox->isChecked())
                {
                    ProfileManager().setSuppressProxyOverrideWarningEnabled(true);
                }
            }
            else if (conflict && !skipExternalConflictPrompt)
            {
                applicationLogger->appendProfileInfo(
                    profileId,
                    displayName(profileId),
                    QStringLiteral("跳过系统代理覆盖警告，因为已设置了不再提示")
                );
            }

            if (proxyOwnerSetter)
            {
                proxyOwnerSetter(profileId);
            }
            applicationLogger->appendProfileInfo(
                profileId,
                displayName(profileId),
                QStringLiteral("设置系统代理：HTTP 端口 %1，SOCKS5 端口 %2")
                    .arg(httpPort)
                    .arg(socksPort)
            );
            systemProxySession->enable(proxyConfig);
        },
        Qt::SingleShotConnection
    );
    systemProxySession->checkConflict(proxyConfig);
}

void ConnectionUiController::connectAutoStartProfiles(
    bool forceConnectSelected,
    const QString &selectedProfileId
)
{
    const QStringList profileIds = profileService->allProfileIds();
    for (const QString &profileId : profileIds)
    {
        QSettings *settings = profileService->settingsFor(profileId);
        if (settings == nullptr)
        {
            continue;
        }

        const bool autoConnect =
            settings->value("Common/ConnectAfterStart", false).toBool()
            || (forceConnectSelected && profileId == selectedProfileId);
        if (autoConnect)
        {
            connectProfile(profileId);
        }
    }
}

void ConnectionUiController::startConnection(
    const QString &profileId,
    const QString &username,
    const QString &password,
    const QString &phone
)
{
    QSettings *settings = profileService->settingsFor(profileId);
    if (settings == nullptr)
    {
        return;
    }

    const QString name = displayName(profileId);
    ConnectionProfile profile = SettingsProfileLoader::load(
        *settings,
        profileId,
        username,
        password
    );
    if (!phone.isNull())
    {
        profile.endpoint.phone = phone;
    }
    profile.program = CoreExecutable::path();
    const ReconnectPolicy reconnectPolicy{
        settings->value("Common/AutoReconnect", false).toBool(),
        settings->value("Common/ReconnectTime", 1).toInt() * 1000
    };

    const ConnectionManager::StartResult result =
        connectionManager->startSession(profileId, name, profile, reconnectPolicy);
    if (!result.started)
    {
        if (!result.errorMessage.isEmpty())
        {
            QMessageBox::warning(parentWidget, "无法启动连接", result.errorMessage);
        }
        return;
    }

    applicationLogger->appendProfileInfo(
        profileId,
        name,
        QStringLiteral("正在启动连接（SOCKS5 :%1，HTTP :%2）")
            .arg(settings->value("VPN/SOCKS5Port").toInt())
            .arg(settings->value("VPN/HTTPPort").toInt())
    );

    if (settings->value("Common/AutoSetProxy", false).toBool())
    {
        const std::optional<QString> currentOwner =
            proxyOwnerGetter ? proxyOwnerGetter() : std::nullopt;
        if (!systemProxySession->isEnabled()
            && !systemProxySession->isBusy()
            && !currentOwner.has_value()
            && connectionManager->activeProfileIds().size() <= 1)
        {
            enableSystemProxyFor(profileId);
        }
        else
        {
            applicationLogger->appendProfileInfo(
                profileId,
                name,
                QStringLiteral("系统代理已由其他连接占用或当前为多连接模式，未自动设置系统代理")
            );
        }
    }
}

void ConnectionUiController::showConnectionError(
    const QString &displayName,
    CoreError error
)
{
    QString message;
    switch (error)
    {
    case CoreError::INVALID_DETAIL:
        message = "登录失败！\n请检查设置中的网络账号和密码是否设置正确。";
        break;
    case CoreError::BRUTE_FORCE:
        message = "登录失败！\n登录尝试过于频繁，IP 被风控，请稍后重试或换用 EasyConnect。";
        break;
    case CoreError::OTHER_LOGIN_FAILED:
        message = "登录失败！\n未知原因，可将日志反馈给开发者以便调查。";
        break;
    case CoreError::ACCESS_DENIED:
        message = "权限不足！\n请关闭程序，点击右键以管理员身份运行。";
        break;
    case CoreError::LISTEN_FAILED:
        message = "监听失败！\n请检查对应配置的 SOCKS5/HTTP 端口是否被其他程序占用，或在设置中更换端口。";
        break;
    case CoreError::CLIENT_FAILED:
        message = "连接失败！\n可能是响应超时，请检查本地网络配置是否正常，服务器设置是否正确。";
        break;
    case CoreError::CAPTCHA_FAILED:
        message = "登录失败！\n验证码问题，可能是验证码已过期或者有误。";
        break;
    case CoreError::PROGRAM_NOT_FOUND:
        message = "程序未找到！\n请检查核心是否在正确路径下，检查是否解压在当前目录下。";
        break;
    case CoreError::INTERACTIVE_ERROR:
        message = "登录失败！\n请检查您的输入是否正确，检查是否完成 SSO 登录。";
        break;
    case CoreError::AUTH_NOT_AVAILABLE:
        message = "认证方式/登录域不可用！\n请通过“获取认证方式”按钮配置认证方式。";
        break;
    case CoreError::AUTH_EXPIRED:
        message = "认证已过期！\n请重新登录。";
        break;
    case CoreError::OTHER:
        message = "其它错误！\n未知原因，可将日志反馈给开发者以便调查。";
        break;
    case CoreError::NONE:
        return;
    }
    QMessageBox::critical(
        parentWidget,
        QStringLiteral("错误 - ") + displayName,
        QStringLiteral("配置「%1」出现错误：\n\n%2").arg(displayName, message)
    );
}
