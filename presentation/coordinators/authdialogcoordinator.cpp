#include "authdialogcoordinator.h"

#include <QCheckBox>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QTimer>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QWidget>

#include <utility>

#include "presentation/dialogs/graphcaptchawindow/graphcaptchawindow.h"
#include "presentation/dialogs/loginwindow/loginwindow.h"
#include "presentation/dialogs/ssologinwebview/ssologinwebview.h"
#include "presentation/dialogs/sudowindow/sudowindow.h"
#include "infrastructure/platform/macappintegration.h"

AuthDialogCoordinator::AuthDialogCoordinator(
    QWidget *parentWidget,
    ProfileSettingsProvider settingsProvider,
    DisplayNameProvider displayNameProvider,
    SessionActiveChecker sessionActiveChecker,
    QObject *parent
)
    : QObject(parent),
      parentWidget(parentWidget),
      settingsProvider(std::move(settingsProvider)),
      displayNameProvider(std::move(displayNameProvider)),
      sessionActiveChecker(std::move(sessionActiveChecker))
{
}

void AuthDialogCoordinator::setProfileSettingsProvider(ProfileSettingsProvider provider)
{
    settingsProvider = std::move(provider);
}

void AuthDialogCoordinator::setDisplayNameProvider(DisplayNameProvider provider)
{
    displayNameProvider = std::move(provider);
}

void AuthDialogCoordinator::setSessionActiveChecker(SessionActiveChecker checker)
{
    sessionActiveChecker = std::move(checker);
}

QSettings *AuthDialogCoordinator::settingsFor(const QString &profileId) const
{
    return settingsProvider ? settingsProvider(profileId) : nullptr;
}

QString AuthDialogCoordinator::displayNameFor(const QString &profileId) const
{
    if (displayNameProvider)
    {
        return displayNameProvider(profileId);
    }
    return profileId.isEmpty() ? QStringLiteral("默认") : profileId;
}

QString AuthDialogCoordinator::titled(const QString &profileId, const QString &title) const
{
    return QStringLiteral("[%1] %2").arg(displayNameFor(profileId), title);
}

void AuthDialogCoordinator::requestLogin(
    const QString &profileId,
    const QString &username,
    const QString &password
)
{
    enqueueRequest({
        RequestKind::Login,
        profileId,
        username,
        password,
        false,
        false
    });
}

void AuthDialogCoordinator::requestPhoneNumber(
    const QString &profileId,
    const QString &countryCode,
    const QString &phoneNumber
)
{
    enqueueRequest({
        RequestKind::PhoneNumber,
        profileId,
        countryCode,
        phoneNumber,
        false,
        false
    });
}

void AuthDialogCoordinator::requestSudoPassword(const QString &profileId)
{
    enqueueRequest({
        RequestKind::SudoPassword,
        profileId,
        {},
        {},
        false,
        true
    });
}

void AuthDialogCoordinator::requestGraphCaptcha(
    const QString &profileId,
    const QString &graphFile
)
{
    enqueueRequest({
        RequestKind::GraphCaptcha,
        profileId,
        graphFile,
        {},
        false,
        true
    });
}

void AuthDialogCoordinator::requestSmsCode(
    const QString &profileId,
    bool showSkipSecondaryAuthOption
)
{
    enqueueRequest({
        RequestKind::SmsCode,
        profileId,
        {},
        {},
        showSkipSecondaryAuthOption,
        true
    });
}

void AuthDialogCoordinator::requestTotpCode(const QString &profileId)
{
    enqueueRequest({
        RequestKind::TotpCode,
        profileId,
        {},
        {},
        false,
        true
    });
}

void AuthDialogCoordinator::requestRadiusCode(
    const QString &profileId,
    bool showSkipSecondaryAuthOption
)
{
    enqueueRequest({
        RequestKind::RadiusCode,
        profileId,
        {},
        {},
        showSkipSecondaryAuthOption,
        true
    });
}

void AuthDialogCoordinator::requestSsoLogin(const QString &profileId)
{
    enqueueRequest({
        RequestKind::SsoLogin,
        profileId,
        {},
        {},
        false,
        true
    });
}

void AuthDialogCoordinator::cancelPendingForProfile(const QString &profileId)
{
    for (qsizetype i = pendingRequests.size() - 1; i >= 0; --i)
    {
        if (pendingRequests.at(i).profileId == profileId)
        {
            pendingRequests.removeAt(i);
        }
    }

    if (activeDialog && activeProfileId == profileId && activeNonModalDialog != nullptr)
    {
        suppressCancelForActive = true;
        const bool wasVisible = activeNonModalDialog->isVisible();
        activeNonModalDialog->close();
        if (!wasVisible && activeNonModalDialog != nullptr
            && activeNonModalDialog->testAttribute(Qt::WA_DeleteOnClose))
        {
            activeNonModalDialog->deleteLater();
        }
    }
}

void AuthDialogCoordinator::enqueueRequest(AuthRequest request)
{
    pendingRequests.append(std::move(request));
    if (!activeDialog)
    {
        processNextRequest();
    }
}

void AuthDialogCoordinator::processNextRequest()
{
    if (activeDialog)
    {
        return;
    }

    while (!pendingRequests.isEmpty())
    {
        const AuthRequest request = pendingRequests.takeFirst();
        if (request.requiresActiveSession
            && sessionActiveChecker
            && !sessionActiveChecker(request.profileId))
        {
            continue;
        }

        activeDialog = true;
        activeProfileId = request.profileId;
        suppressCancelForActive = false;

        switch (request.kind)
        {
        case RequestKind::Login:
            showLoginDialog(request);
            return;
        case RequestKind::PhoneNumber:
            showPhoneNumberDialog(request);
            return;
        case RequestKind::SudoPassword:
            showSudoPasswordDialog(request);
            return;
        case RequestKind::GraphCaptcha:
            showGraphCaptchaDialog(request);
            return;
        case RequestKind::SmsCode:
            showSmsCodeDialog(request);
            return;
        case RequestKind::RadiusCode:
            showRadiusCodeDialog(request);
            return;
        case RequestKind::TotpCode:
            showTotpCodeDialog(request);
            return;
        case RequestKind::SsoLogin:
            showSsoLoginDialog(request);
            return;
        }
    }
}

void AuthDialogCoordinator::finishActiveDialog()
{
    activeDialog = false;
    activeProfileId.clear();
    activeNonModalDialog.clear();
    suppressCancelForActive = false;

    if (!pendingRequests.isEmpty())
    {
        QTimer::singleShot(0, this, &AuthDialogCoordinator::processNextRequest);
    }
}

void AuthDialogCoordinator::showLoginDialog(const AuthRequest &request)
{
    const QString profileId = request.profileId;
    loginWindow = new LoginWindow(parentWidget);
    loginWindow->setAttribute(Qt::WA_DeleteOnClose);
    loginWindow->setWindowTitle(titled(profileId, QStringLiteral("登录")));
    loginWindow->setDetail(request.text1, request.text2);
    activeNonModalDialog = loginWindow;

    connect(loginWindow, &LoginWindow::login, this,
            [this, profileId](const QString &username, const QString &password, bool saveDetails)
            {
                emit loginSubmitted(profileId, username, password, saveDetails);
            });
    connect(loginWindow, &QObject::destroyed, this, &AuthDialogCoordinator::finishActiveDialog);
    loginWindow->show();
    loginWindow->raise();
    loginWindow->activateWindow();
    MacAppIntegration::activateApplication();
}

void AuthDialogCoordinator::showPhoneNumberDialog(const AuthRequest &request)
{
    const QString profileId = request.profileId;
    auto *dialog = new QDialog(parentWidget);
    phoneNumberDialog = dialog;
    activeNonModalDialog = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::WindowModal);
    dialog->setWindowTitle(titled(profileId, QStringLiteral("短信验证")));

    auto *layout = new QVBoxLayout(dialog);
    layout->addWidget(new QLabel(
        QStringLiteral("请输入接收验证码的手机号码（配置「%1」）：").arg(displayNameFor(profileId)),
        dialog
    ));

    auto *phoneLayout = new QHBoxLayout;
    phoneLayout->addWidget(new QLabel("+", dialog));
    auto *countryCodeEdit = new QLineEdit(request.text1, dialog);
    countryCodeEdit->setObjectName("countryCodeLineEdit");
    countryCodeEdit->setMaximumWidth(60);
    countryCodeEdit->setPlaceholderText("国家码");
    phoneLayout->addWidget(countryCodeEdit);
    phoneLayout->addWidget(new QLabel("-", dialog));
    auto *phoneNumberEdit = new QLineEdit(request.text2, dialog);
    phoneNumberEdit->setObjectName("phoneNumberLineEdit");
    phoneNumberEdit->setPlaceholderText("手机号码");
    phoneLayout->addWidget(phoneNumberEdit);
    layout->addLayout(phoneLayout);

    auto *saveCheckBox = new QCheckBox("记住手机号码（可在设置中删除）", dialog);
    layout->addWidget(saveCheckBox);

    auto *buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
        dialog
    );
    connect(
        buttonBox,
        &QDialogButtonBox::accepted,
        dialog,
        [this, dialog, profileId, countryCodeEdit, phoneNumberEdit, saveCheckBox]()
        {
            const QString submittedCountryCode = countryCodeEdit->text().trimmed();
            const QString submittedPhoneNumber = phoneNumberEdit->text().trimmed();
            if (submittedCountryCode.isEmpty() || submittedPhoneNumber.isEmpty())
            {
                QMessageBox::warning(
                    dialog,
                    "警告",
                    "国家码或手机号码不能为空。"
                );
                return;
            }

            emit phoneNumberSubmitted(
                profileId,
                submittedCountryCode,
                submittedPhoneNumber,
                saveCheckBox->isChecked()
            );
            dialog->accept();
        }
    );
    connect(buttonBox, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(dialog, &QObject::destroyed, this, &AuthDialogCoordinator::finishActiveDialog);
    layout->addWidget(buttonBox);

    if (request.text2.isEmpty())
    {
        phoneNumberEdit->setFocus();
    }
    else
    {
        countryCodeEdit->setFocus();
    }
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
    MacAppIntegration::activateApplication();
}

void AuthDialogCoordinator::showSudoPasswordDialog(const AuthRequest &request)
{
    const QString profileId = request.profileId;
    sudoWindow = new SudoWindow(parentWidget);
    sudoWindow->setAttribute(Qt::WA_DeleteOnClose);
    sudoWindow->setWindowTitle(titled(profileId, QStringLiteral("需要管理员权限")));
    activeNonModalDialog = sudoWindow;

    connect(sudoWindow, &SudoWindow::sudo, this,
            [this, profileId](const QString &password, bool remember)
            {
                emit sudoPasswordSubmitted(profileId, password, remember);
            });
    connect(sudoWindow, &QDialog::rejected, this,
            [this, profileId]()
            {
                if (!suppressCancelForActive)
                {
                    emit sudoPasswordSubmitted(profileId, {}, false);
                }
            });
    connect(sudoWindow, &QObject::destroyed, this, &AuthDialogCoordinator::finishActiveDialog);
    sudoWindow->show();
    sudoWindow->raise();
    sudoWindow->activateWindow();
    MacAppIntegration::activateApplication();
}

void AuthDialogCoordinator::showGraphCaptchaDialog(const AuthRequest &request)
{
    const QString profileId = request.profileId;
    const QString displayName = displayNameFor(profileId);
    qInfo().noquote() << QStringLiteral("[%1] 需要图形验证码").arg(displayName);

    QSettings *profileSettings = settingsFor(profileId);
    const bool textInputMode = profileSettings == nullptr
        || profileSettings->value("ZJUConnect/Protocol", "easyconnect").toString() == "easyconnect";

    graphCaptchaWindow = new GraphCaptchaWindow(parentWidget);
    graphCaptchaWindow->setAttribute(Qt::WA_DeleteOnClose);
    graphCaptchaWindow->setWindowTitle(titled(profileId, QStringLiteral("图形验证码")));
    graphCaptchaWindow->setGraph(request.text1, textInputMode);
    activeNonModalDialog = graphCaptchaWindow;

    connect(graphCaptchaWindow, &GraphCaptchaWindow::finishCaptcha, this,
            [this, profileId, displayName](const QByteArray &captcha)
            {
                qInfo().noquote() << QStringLiteral("[%1] 图形验证码已提交").arg(displayName);
                emit interactiveInputSubmitted(profileId, captcha + "\n");
            });
    connect(graphCaptchaWindow, &GraphCaptchaWindow::cancelled, this,
            [this, profileId, displayName]()
            {
                if (!suppressCancelForActive)
                {
                    qInfo().noquote() << QStringLiteral("[%1] 图形验证码输入已取消").arg(displayName);
                    emit interactiveInputCancelled(profileId);
                }
            });
    connect(graphCaptchaWindow, &QObject::destroyed, this, &AuthDialogCoordinator::finishActiveDialog);
    graphCaptchaWindow->show();
    graphCaptchaWindow->raise();
    graphCaptchaWindow->activateWindow();
    MacAppIntegration::activateApplication();
}

void AuthDialogCoordinator::showSmsCodeDialog(const AuthRequest &request)
{
    const QString profileId = request.profileId;
    const QString displayName = displayNameFor(profileId);
    const bool showSkipSecondaryAuthOption = request.flag;

    qInfo().noquote() << QStringLiteral("[%1] 需要短信验证码").arg(displayName);

    QDialog dialog(parentWidget);
    dialog.setWindowTitle(titled(profileId, QStringLiteral("短信验证码")));
    activeNonModalDialog = &dialog;

    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(
        QStringLiteral("请输入「%1」的短信验证码：").arg(displayName),
        &dialog
    ));

    auto *codeEdit = new QLineEdit(&dialog);
    layout->addWidget(codeEdit);

    auto *skipCheckBox = new QCheckBox("跳过以后的短信验证", &dialog);
    skipCheckBox->setVisible(showSkipSecondaryAuthOption);
    layout->addWidget(skipCheckBox);

    auto *buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
        &dialog
    );
    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttonBox);

    MacAppIntegration::activateApplication();
    const bool accepted = dialog.exec() == QDialog::Accepted;
    if (!accepted)
    {
        if (!suppressCancelForActive
            && (!sessionActiveChecker || sessionActiveChecker(profileId)))
        {
            qInfo().noquote() << QStringLiteral("[%1] 短信验证码输入已取消").arg(displayName);
            emit interactiveInputCancelled(profileId);
        }
        finishActiveDialog();
        return;
    }

    QByteArray input = codeEdit->text().toLocal8Bit();
    if (showSkipSecondaryAuthOption && skipCheckBox->isChecked())
    {
        input.prepend('$');
    }

    if (!sessionActiveChecker || sessionActiveChecker(profileId))
    {
        qInfo().noquote() << QStringLiteral("[%1] 短信验证码已提交").arg(displayName);
        emit interactiveInputSubmitted(profileId, input + "\n");
    }
    finishActiveDialog();
}

void AuthDialogCoordinator::showRadiusCodeDialog(const AuthRequest &request)
{
    const QString profileId = request.profileId;
    const QString displayName = displayNameFor(profileId);
    const bool showSkipSecondaryAuthOption = request.flag;

    qInfo().noquote() << QStringLiteral("[%1] 需要 RADIUS 动态口令（短信验证码）").arg(displayName);

    QDialog dialog(parentWidget);
    dialog.setWindowTitle(titled(profileId, QStringLiteral("RADIUS 动态口令")));
    activeNonModalDialog = &dialog;

    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(
        QStringLiteral("请输入「%1」收到的短信验证码（RADIUS token）：").arg(displayName),
        &dialog
    ));

    auto *codeEdit = new QLineEdit(&dialog);
    layout->addWidget(codeEdit);

    auto *skipCheckBox = new QCheckBox("跳过以后的二次认证", &dialog);
    skipCheckBox->setVisible(showSkipSecondaryAuthOption);
    layout->addWidget(skipCheckBox);

    auto *buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
        &dialog
    );
    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttonBox);

    MacAppIntegration::activateApplication();
    const bool accepted = dialog.exec() == QDialog::Accepted;
    if (!accepted)
    {
        if (!suppressCancelForActive
            && (!sessionActiveChecker || sessionActiveChecker(profileId)))
        {
            qInfo().noquote() << QStringLiteral("[%1] RADIUS 动态口令输入已取消").arg(displayName);
            emit interactiveInputCancelled(profileId);
        }
        finishActiveDialog();
        return;
    }

    QByteArray input = codeEdit->text().toLocal8Bit();
    if (showSkipSecondaryAuthOption && skipCheckBox->isChecked())
    {
        input.prepend('$');
    }

    if (!sessionActiveChecker || sessionActiveChecker(profileId))
    {
        qInfo().noquote() << QStringLiteral("[%1] RADIUS 动态口令已提交").arg(displayName);
        emit interactiveInputSubmitted(profileId, input + "\n");
    }
    finishActiveDialog();
}

void AuthDialogCoordinator::showTotpCodeDialog(const AuthRequest &request)
{
    const QString profileId = request.profileId;
    const QString displayName = displayNameFor(profileId);

    qInfo().noquote() << QStringLiteral("[%1] 需要 TOTP 验证码").arg(displayName);
    MacAppIntegration::activateApplication();
    bool accepted = false;
    const QString totp = QInputDialog::getText(
        parentWidget,
        titled(profileId, QStringLiteral("TOTP 验证码")),
        QStringLiteral("请输入「%1」的 TOTP 验证码：").arg(displayName),
        QLineEdit::Normal,
        "",
        &accepted
    );
    if (!accepted)
    {
        if (!sessionActiveChecker || sessionActiveChecker(profileId))
        {
            qInfo().noquote() << QStringLiteral("[%1] TOTP 验证码输入已取消").arg(displayName);
            emit interactiveInputCancelled(profileId);
        }
        finishActiveDialog();
        return;
    }

    qInfo().noquote() << QStringLiteral("[%1] TOTP 验证码已提交").arg(displayName);
    emit interactiveInputSubmitted(profileId, totp.toLocal8Bit() + "\n");
    finishActiveDialog();
}

void AuthDialogCoordinator::showSsoLoginDialog(const AuthRequest &request)
{
    const QString profileId = request.profileId;
    const QString displayName = displayNameFor(profileId);
    QSettings *profileSettings = settingsFor(profileId);
    if (profileSettings == nullptr)
    {
        finishActiveDialog();
        return;
    }

    const QString serverHost =
        profileSettings->value("ZJUConnect/ServerAddress", "trust.hitsz.edu.cn").toString();
    const int serverPort = profileSettings->value("ZJUConnect/ServerPort", 443).toInt();
    QUrl serverUrl;
    serverUrl.setScheme("https");
    serverUrl.setHost(serverHost);
    if (serverPort != 443)
    {
        serverUrl.setPort(serverPort);
    }

    QString ssoUrl = profileSettings->value("ZJUConnect/LoginURL").toString();
    if (ssoUrl.isEmpty())
    {
        QUrl defaultSsoUrl = serverUrl;
        defaultSsoUrl.setPath("/passport/v1/public/casLogin");
        QUrlQuery query;
        query.addQueryItem(
            "sfDomain",
            profileSettings->value("ZJUConnect/LoginDomain").toString()
        );
        defaultSsoUrl.setQuery(query);
        ssoUrl = defaultSsoUrl.toString();
    }
    if (ssoUrl.startsWith('/'))
    {
        ssoUrl = serverUrl.resolved(QUrl(ssoUrl)).toString();
    }

    const QString savedUsername =
        profileSettings->value("Credential/Username").toString();
    const QString savedPassword = QString::fromUtf8(QByteArray::fromBase64(
        profileSettings->value("Credential/Password").toString().toUtf8()
    ));
    const bool ssoAutoLogin =
        profileSettings->value("ZJUConnect/SsoAutoLogin", false).toBool();
    const bool ssoSilentAutoLogin =
        profileSettings->value("ZJUConnect/SsoSilentAutoLogin", true).toBool();

    qInfo().noquote() << QStringLiteral("[%1] 单点登录：%2").arg(displayName, ssoUrl);
    ssoLoginWebView = new SsoLoginWebView(parentWidget, profileId);
    ssoLoginWebView->setAttribute(Qt::WA_DeleteOnClose);
    ssoLoginWebView->setWindowTitle(titled(profileId, QStringLiteral("SSO 登录")));
    ssoLoginWebView->setCallbackServerUrl(serverUrl);
    ssoLoginWebView->setAutoLoginConfig(
        savedUsername,
        savedPassword,
        ssoAutoLogin,
        ssoSilentAutoLogin
    );
    ssoLoginWebView->setInitialUrl(QUrl::fromUserInput(ssoUrl));
    activeNonModalDialog = ssoLoginWebView;

    connect(ssoLoginWebView, &SsoLoginWebView::credentialsCaptured, this,
            [this, profileId](const QString &username, const QString &password)
            {
                if (suppressCancelForActive || username.isEmpty() || password.isEmpty())
                {
                    return;
                }
                QSettings *settings = settingsFor(profileId);
                if (settings == nullptr)
                {
                    return;
                }
                settings->setValue("Credential/Username", username);
                settings->setValue(
                    "Credential/Password",
                    QString(password.toUtf8().toBase64())
                );
                settings->setValue("ZJUConnect/SsoAutoLogin", true);
                settings->sync();
            });
    connect(ssoLoginWebView, &SsoLoginWebView::loginCompleted, this,
            [this, profileId](const QString &url)
            {
                if (!suppressCancelForActive || !url.isEmpty())
                {
                    emit interactiveInputSubmitted(profileId, url.toLocal8Bit() + "\n");
                }
            });
    connect(ssoLoginWebView, &QObject::destroyed, this, &AuthDialogCoordinator::finishActiveDialog);
    ssoLoginWebView->startLogin();
}
