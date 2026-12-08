#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QDebug>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QTimer>
#include <QWheelEvent>

#include <memory>

#include "application/defaultsettings.h"
#include "application/profileservice.h"
#include "infrastructure/settings/profilemanager.h"
#include "presentation/dialogs/appsettingswindow/appsettingswindow.h"
#include "presentation/dialogs/extrasettingwindow/extrasettingwindow.h"
#include "presentation/dialogs/settingwindow/settingwindow.h"
#include "presentation/widgets/toggleswitch.h"

namespace
{
bool testToggleSwitchBehavior()
{
    ToggleSwitch toggle;
    toggle.show();
    int toggledCount = 0;
    QObject::connect(&toggle, &QAbstractButton::toggled, [&toggledCount](bool) { ++toggledCount; });

    if (toggle.isChecked() || toggle.sizeHint().width() <= 0 || toggle.sizeHint().height() <= 0)
    {
        qCritical() << "ToggleSwitch initial state or sizeHint invalid";
        return false;
    }

    toggle.setChecked(true);
    if (!toggle.isChecked() || toggledCount != 1)
    {
        qCritical() << "ToggleSwitch setChecked(true) failed";
        return false;
    }

    toggle.click();
    if (toggle.isChecked() || toggledCount != 2)
    {
        qCritical() << "ToggleSwitch click() toggle failed";
        return false;
    }

    toggle.setEnabled(false);
    toggle.click();
    if (toggle.isChecked() || toggledCount != 2)
    {
        qCritical() << "Disabled ToggleSwitch should ignore clicks";
        return false;
    }

    return true;
}

bool testSettingWindowLoadsAndSavesProfileSettings()
{
    QTemporaryDir tempDir;
    const QString iniPath = QDir(tempDir.path()).filePath(QStringLiteral("test_profile.ini"));
    QSettings settings(iniPath, QSettings::IniFormat);
    DefaultSettings::reset(settings);
    settings.setValue("VPN/Protocol", "atrust");
    settings.setValue("VPN/AuthType", "cas");
    settings.setValue("VPN/ServerAddress", "vpn.example.edu.cn");
    settings.setValue("VPN/ServerPort", 443);
    settings.setValue("VPN/KeepAlive", false);
    settings.setValue("VPN/KeepAliveURL", "http://10.0.0.1/");
    settings.sync();

    auto *window = new SettingWindow(nullptr, &settings, QStringLiteral("example"), QStringLiteral("Example"), false);
    window->show();
    QApplication::processEvents();

    if (window->findChild<ToggleSwitch *>(QStringLiteral("zjuDefaultSwitch")) != nullptr
        || window->findChild<ToggleSwitch *>(QStringLiteral("autoStartSwitch")) != nullptr
        || window->findChild<ToggleSwitch *>(QStringLiteral("showTrayIconSwitch")) != nullptr
        || window->findChild<ToggleSwitch *>(QStringLiteral("showDockIconSwitch")) != nullptr
        || window->findChild<ToggleSwitch *>(QStringLiteral("checkUpdateAfterStartSwitch")) != nullptr
        || window->findChild<ToggleSwitch *>(QStringLiteral("suppressProxyOverrideWarningSwitch")) != nullptr)
    {
        qCritical() << "SettingWindow should not expose global or removed switches";
        delete window;
        return false;
    }

    for (const QLabel *label : window->findChildren<QLabel *>())
    {
        if (label->text().contains(QStringLiteral("配置版本信息")))
        {
            qCritical() << "SettingWindow should not display internal ConfigVersion";
            delete window;
            return false;
        }
    }

    auto *keepAliveSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("keepAliveSwitch"));
    auto *keepAliveUrlEdit = window->findChild<QLineEdit *>(QStringLiteral("keepAliveUrlLineEdit"));
    auto *multiLineSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("multiLineSwitch"));
    auto *bestNodesSpinBox = window->findChild<QSpinBox *>(QStringLiteral("updateBestNodesIntervalSpinBox"));
    auto *authTypeComboBox = window->findChild<QComboBox *>(QStringLiteral("authTypeComboBox"));
    auto *serverPortSpinBox = window->findChild<QSpinBox *>(QStringLiteral("serverPortSpinBox"));
    auto *autoReconnectSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("autoReconnectSwitch"));
    auto *ssoAutoLoginSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("ssoAutoLoginSwitch"));
    auto *connectAfterStartSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("connectAfterStartSwitch"));
    auto *applyButton = window->findChild<QPushButton *>(QStringLiteral("applyButton"));

    if (!keepAliveSwitch || !keepAliveUrlEdit || !multiLineSwitch || !bestNodesSpinBox
        || !authTypeComboBox || !serverPortSpinBox || !autoReconnectSwitch || !ssoAutoLoginSwitch
        || !connectAfterStartSwitch || !applyButton)
    {
        qCritical() << "Missing expected SettingWindow controls";
        delete window;
        return false;
    }

    const QList<QSpinBox *> spinBoxes = window->findChildren<QSpinBox *>();
    if (spinBoxes.size() != 6)
    {
        qCritical() << "Expected 6 QSpinBox controls, got:" << spinBoxes.size();
        delete window;
        return false;
    }
    for (QSpinBox *spinBox : spinBoxes)
    {
        if (spinBox->buttonSymbols() != QAbstractSpinBox::NoButtons)
        {
            qCritical() << "SpinBox still has arrow buttons:" << spinBox->objectName();
            delete window;
            return false;
        }
        if (!spinBox->suffix().isEmpty())
        {
            qCritical() << "SpinBox should not embed unit suffix:" << spinBox->objectName();
            delete window;
            return false;
        }
    }

    if (bestNodesSpinBox->isEnabled())
    {
        qCritical() << "updateBestNodesIntervalSpinBox should be disabled when MultiLine is false";
        delete window;
        return false;
    }
    multiLineSwitch->setChecked(true);
    if (!bestNodesSpinBox->isEnabled())
    {
        qCritical() << "updateBestNodesIntervalSpinBox should enable when multiLineSwitch is checked";
        delete window;
        return false;
    }
    multiLineSwitch->setChecked(false);

    const int portBeforeWheel = serverPortSpinBox->value();
    QWheelEvent spinWheel(
        QPointF(10, 10),
        QPointF(10, 10),
        QPoint(0, 120),
        QPoint(0, 120),
        Qt::NoButton,
        Qt::NoModifier,
        Qt::ScrollUpdate,
        false
    );
    QApplication::sendEvent(serverPortSpinBox, &spinWheel);
    if (serverPortSpinBox->value() != portBeforeWheel)
    {
        qCritical() << "Wheel event accidentally altered QSpinBox value";
        delete window;
        return false;
    }

    const int authIndexBeforeWheel = authTypeComboBox->currentIndex();
    QApplication::sendEvent(authTypeComboBox, &spinWheel);
    if (authTypeComboBox->currentIndex() != authIndexBeforeWheel)
    {
        qCritical() << "Wheel event accidentally altered QComboBox value";
        delete window;
        return false;
    }

    if (keepAliveSwitch->isChecked() || keepAliveUrlEdit->isEnabled())
    {
        qCritical() << "keepAliveUrlLineEdit should be disabled when KeepAlive is false";
        delete window;
        return false;
    }

    if (!ssoAutoLoginSwitch->isEnabled())
    {
        qCritical() << "ssoAutoLoginSwitch should be enabled for aTrust CAS profile";
        delete window;
        return false;
    }

    keepAliveSwitch->setChecked(true);
    if (!keepAliveUrlEdit->isEnabled())
    {
        qCritical() << "keepAliveUrlLineEdit should enable when keepAliveSwitch is checked";
        delete window;
        return false;
    }

    autoReconnectSwitch->setChecked(true);
    ssoAutoLoginSwitch->setChecked(true);
    connectAfterStartSwitch->setChecked(true);

    int appliedCount = 0;
    QObject::connect(window, &SettingWindow::settingsApplied, [&appliedCount](const QString &)
    {
        ++appliedCount;
    });
    applyButton->click();
    QApplication::processEvents();

    if (appliedCount != 1)
    {
        qCritical() << "Expected settingsApplied signal once, got:" << appliedCount;
        delete window;
        return false;
    }

    if (!settings.value("VPN/KeepAlive").toBool()
        || !settings.value("Common/AutoReconnect").toBool()
        || !settings.value("Common/ConnectAfterStart").toBool()
        || !settings.value("VPN/SsoAutoLogin").toBool())
    {
        qCritical() << "Profile settings were not persisted by Apply";
        delete window;
        return false;
    }

    window->close();
    QApplication::processEvents();
    return true;
}

bool testAppSettingsWindowLoadsSavesAndBackupControls()
{
    const QString testConfigDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir(testConfigDir).removeRecursively();

    ProfileService service(std::make_unique<ProfileManager>());
    const QString campusId = service.createBlankProfile(QStringLiteral("campus"));
    const QString labId = service.createBlankProfile(QStringLiteral("lab"));
    if (campusId.isEmpty() || labId.isEmpty())
    {
        qCritical() << "Failed to create profiles for AppSettingsWindow test";
        return false;
    }

    auto *window = new AppSettingsWindow(&service);
    window->show();
    QApplication::processEvents();

    auto *checkUpdateSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("checkUpdateAfterStartSwitch"));
    auto *suppressWarningSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("suppressProxyOverrideWarningSwitch"));
    auto *showTraySwitch = window->findChild<ToggleSwitch *>(QStringLiteral("showTrayIconSwitch"));
    auto *backupList = window->findChild<QListWidget *>(QStringLiteral("backupProfileListWidget"));
    auto *selectAllBtn = window->findChild<QPushButton *>(QStringLiteral("selectAllProfilesButton"));
    auto *clearSelectionBtn = window->findChild<QPushButton *>(QStringLiteral("clearSelectionButton"));
    auto *exportSelectedBtn = window->findChild<QPushButton *>(QStringLiteral("exportSelectedButton"));
    auto *exportAllBtn = window->findChild<QPushButton *>(QStringLiteral("exportAllButton"));
    auto *applyButton = window->findChild<QPushButton *>(QStringLiteral("applyButton"));

    if (!checkUpdateSwitch || !suppressWarningSwitch || !showTraySwitch || !backupList
        || !selectAllBtn || !clearSelectionBtn || !exportSelectedBtn || !exportAllBtn || !applyButton)
    {
        qCritical() << "AppSettingsWindow missing expected controls";
        delete window;
        return false;
    }

    if (backupList->count() != 2 || !exportAllBtn->isEnabled())
    {
        qCritical() << "AppSettingsWindow profile list should contain 2 profiles";
        delete window;
        return false;
    }

    clearSelectionBtn->click();
    if (exportSelectedBtn->isEnabled())
    {
        qCritical() << "exportSelectedButton should disable when 0 profiles checked";
        delete window;
        return false;
    }

    selectAllBtn->click();
    if (!exportSelectedBtn->isEnabled() || selectAllBtn->isEnabled())
    {
        qCritical() << "selectAllProfilesButton state mismatch after selecting all";
        delete window;
        return false;
    }

#ifdef Q_OS_MACOS
    auto *showDockSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("showDockIconSwitch"));
    if (showDockSwitch == nullptr)
    {
        qCritical() << "Missing showDockIconSwitch on macOS";
        delete window;
        return false;
    }
    showDockSwitch->setChecked(false);
    showTraySwitch->setChecked(false);
    if (!showDockSwitch->isChecked())
    {
        qCritical() << "macOS anti-lockout did not re-enable Dock icon when Tray icon unchecked";
        delete window;
        return false;
    }
    showDockSwitch->setChecked(false);
#endif

    checkUpdateSwitch->setChecked(false);
    suppressWarningSwitch->setChecked(true);

    int appliedCount = 0;
    QObject::connect(window, &AppSettingsWindow::settingsApplied, [&appliedCount]()
    {
        ++appliedCount;
    });
    applyButton->click();
    QApplication::processEvents();

    const ProfileManager manager;
    if (appliedCount != 1
        || manager.checkUpdateAfterStartEnabled()
        || !manager.suppressProxyOverrideWarningEnabled())
    {
        qCritical() << "Global preferences did not persist from AppSettingsWindow";
        delete window;
        return false;
    }
#ifdef Q_OS_MACOS
    if (manager.showDockIconEnabled() || !manager.showTrayIconEnabled())
    {
        qCritical() << "Global Dock/Tray appearance settings did not persist properly";
        delete window;
        return false;
    }
#endif

    window->close();
    QApplication::processEvents();
    return true;
}
bool testDefaultSettingsHaveNoPresetServer()
{
    QTemporaryDir tempDir;
    const QString iniPath = QDir(tempDir.path()).filePath(QStringLiteral("defaults.ini"));
    QSettings settings(iniPath, QSettings::IniFormat);
    DefaultSettings::reset(settings);

    const bool ok =
        settings.value("VPN/Protocol").toString() == QLatin1String("atrust")
        && settings.value("VPN/ServerAddress").toString().isEmpty()
        && settings.value("VPN/LoginDomain").toString().isEmpty()
        && settings.value("VPN/AuthType").toString().isEmpty()
        && !settings.contains("VPN/ZJUDefault")
        && settings.contains("VPN/DisableRemoteDNS");
    if (!ok)
    {
        qCritical() << "DefaultSettings::reset still contains school presets or legacy keys";
    }
    return ok;
}

bool testEasyConnectCertSavesWithoutCredentialPromptAndTrimsFields()
{
    QTemporaryDir tempDir;
    const QString iniPath = QDir(tempDir.path()).filePath(QStringLiteral("trim_and_cert.ini"));
    QSettings settings(iniPath, QSettings::IniFormat);
    DefaultSettings::reset(settings);
    settings.setValue("VPN/Protocol", "easyconnect");
    settings.setValue("VPN/ServerAddress", "vpn.example.com");
    settings.setValue("VPN/ServerPort", 443);
    settings.sync();

    auto *window = new SettingWindow(nullptr, &settings, QStringLiteral("ec"), QStringLiteral("EC"), false);
    window->show();
    QApplication::processEvents();

    auto *serverEdit = window->findChild<QLineEdit *>(QStringLiteral("serverAddressLineEdit"));
    auto *loginDomainEdit = window->findChild<QLineEdit *>(QStringLiteral("loginDomainLineEdit"));
    auto *usernameEdit = window->findChild<QLineEdit *>(QStringLiteral("usernameLineEdit"));
    auto *dnsEdit = window->findChild<QLineEdit *>(QStringLiteral("dnsLineEdit"));
    auto *certFileEdit = window->findChild<QLineEdit *>(QStringLiteral("certFileLineEdit"));
    auto *applyButton = window->findChild<QPushButton *>(QStringLiteral("applyButton"));
    if (!serverEdit || !loginDomainEdit || !usernameEdit || !dnsEdit || !certFileEdit || !applyButton)
    {
        qCritical() << "Missing SettingWindow fields in cert/trim test";
        delete window;
        return false;
    }

    serverEdit->setText(QStringLiteral("  vpn.trimmed.example  "));
    loginDomainEdit->setText(QStringLiteral("  corp  "));
    usernameEdit->setText(QStringLiteral("   "));
    dnsEdit->setText(QStringLiteral("  10.0.0.2  "));
    certFileEdit->setText(QStringLiteral("  /tmp/client.p12  "));

    bool unexpectedModalShown = false;
    QTimer modalGuard;
    modalGuard.setInterval(50);
    QObject::connect(&modalGuard, &QTimer::timeout, [&]()
    {
        if (QWidget *modal = QApplication::activeModalWidget())
        {
            unexpectedModalShown = true;
            modal->close();
        }
    });
    modalGuard.start();

    applyButton->click();
    QApplication::processEvents();
    modalGuard.stop();

    if (unexpectedModalShown)
    {
        qCritical() << "EasyConnect certificate mode should not trigger empty-credential prompt";
        delete window;
        return false;
    }

    const bool ok =
        settings.value("VPN/ServerAddress").toString() == QLatin1String("vpn.trimmed.example")
        && settings.value("VPN/LoginDomain").toString() == QLatin1String("corp")
        && settings.value("Credential/Username").toString().isEmpty()
        && settings.value("VPN/DNS").toString() == QLatin1String("10.0.0.2")
        && settings.value("Credential/CertFile").toString() == QLatin1String("/tmp/client.p12")
        && settings.value("VPN/EasyConnectAuthType").toString() == QLatin1String("certificate");

    window->close();
    QApplication::processEvents();
    if (!ok)
    {
        qCritical() << "SettingWindow did not trim persisted fields properly";
    }
    return ok;
}

bool testExtraSettingWindowParsesHostsTabsAndProxyLines()
{
    ExtraSettingWindow dialog;
    dialog.setup(
        QStringLiteral("1080-80"),
        QString(),
        QStringLiteral("10.0.0.53:internal.example"),
        QStringLiteral("  a.example , , b.example  "),
        QStringLiteral("--flag\n")
    );

    auto *hostsEdit = dialog.findChild<QTextEdit *>(QStringLiteral("hostsTextEdit"));
    auto *proxyEdit = dialog.findChild<QTextEdit *>(QStringLiteral("proxyTextEdit"));
    if (!hostsEdit || !proxyEdit)
    {
        qCritical() << "ExtraSettingWindow missing hostsTextEdit or proxyTextEdit";
        return false;
    }

    hostsEdit->setPlainText(QStringLiteral("internal.example\t10.0.0.53\n  second.example   10.0.0.54  \n"));
    proxyEdit->setPlainText(QStringLiteral("\n  a.example \n\n  b.example  \n"));

    QString capturedDns;
    QString capturedProxy;
    QString capturedExtra;
    QObject::connect(&dialog, &ExtraSettingWindow::applied,
                     [&](const QString &, const QString &, const QString &dns, const QString &proxy, const QString &extra)
                     {
                         capturedDns = dns;
                         capturedProxy = proxy;
                         capturedExtra = extra;
                     });
    dialog.accept();
    QApplication::processEvents();

    const bool ok =
        capturedDns == QLatin1String("10.0.0.53:internal.example,10.0.0.54:second.example")
        && capturedProxy == QLatin1String("a.example,b.example")
        && capturedExtra == QLatin1String("--flag");
    if (!ok)
    {
        qCritical() << "ExtraSettingWindow parsing failed:"
                    << capturedDns << capturedProxy << capturedExtra;
    }
    return ok;
}
} // namespace

int main(int argc, char *argv[])
{
    QStandardPaths::setTestModeEnabled(true);
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("xTrustTest"));

    const QString testConfigDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir(testConfigDir).removeRecursively();

    const bool ok = testToggleSwitchBehavior()
        && testSettingWindowLoadsAndSavesProfileSettings()
        && testAppSettingsWindowLoadsSavesAndBackupControls()
        && testDefaultSettingsHaveNoPresetServer()
        && testEasyConnectCertSavesWithoutCredentialPromptAndTrimsFields()
        && testExtraSettingWindowParsesHostsTabsAndProxyLines();

    QDir(testConfigDir).removeRecursively();
    return ok ? 0 : 1;
}
