#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QDebug>
#include <QDir>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QWheelEvent>

#include "application/defaultsettings.h"
#include "infrastructure/settings/profilemanager.h"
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
    settings.setValue("ZJUConnect/Protocol", "atrust");
    settings.setValue("ZJUConnect/AuthType", "cas");
    settings.setValue("ZJUConnect/ServerAddress", "vpn.example.edu.cn");
    settings.setValue("ZJUConnect/ServerPort", 443);
    settings.setValue("ZJUConnect/KeepAlive", false);
    settings.setValue("ZJUConnect/KeepAliveURL", "http://10.0.0.1/");
    settings.sync();

    auto *window = new SettingWindow(nullptr, &settings, QStringLiteral("example"), QStringLiteral("Example"), false);
    window->show();
    QApplication::processEvents();

    auto *keepAliveSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("keepAliveSwitch"));
    auto *keepAliveUrlEdit = window->findChild<QLineEdit *>(QStringLiteral("keepAliveUrlLineEdit"));
    auto *multiLineSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("multiLineSwitch"));
    auto *bestNodesSpinBox = window->findChild<QSpinBox *>(QStringLiteral("updateBestNodesIntervalSpinBox"));
    auto *authTypeComboBox = window->findChild<QComboBox *>(QStringLiteral("authTypeComboBox"));
    auto *serverPortSpinBox = window->findChild<QSpinBox *>(QStringLiteral("serverPortSpinBox"));
    auto *autoReconnectSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("autoReconnectSwitch"));
    auto *ssoAutoLoginSwitch = window->findChild<ToggleSwitch *>(QStringLiteral("ssoAutoLoginSwitch"));
    auto *showTraySwitch = window->findChild<ToggleSwitch *>(QStringLiteral("showTrayIconSwitch"));
    auto *applyButton = window->findChild<QPushButton *>(QStringLiteral("applyButton"));

    if (!keepAliveSwitch || !keepAliveUrlEdit || !multiLineSwitch || !bestNodesSpinBox
        || !authTypeComboBox || !serverPortSpinBox || !autoReconnectSwitch || !ssoAutoLoginSwitch
        || !showTraySwitch || !applyButton)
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

    if (!settings.value("ZJUConnect/KeepAlive").toBool()
        || !settings.value("Common/AutoReconnect").toBool()
        || !settings.value("ZJUConnect/SsoAutoLogin").toBool())
    {
        qCritical() << "Profile settings were not persisted by Apply";
        delete window;
        return false;
    }

#ifdef Q_OS_MACOS
    const ProfileManager manager;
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

bool testSettingWindowZeroProfileMode()
{
    auto *window = new SettingWindow(nullptr, nullptr, QString(), QString(), false);
    window->show();
    QApplication::processEvents();

    auto *applyButton = window->findChild<QPushButton *>(QStringLiteral("applyButton"));
    auto *showTraySwitch = window->findChild<ToggleSwitch *>(QStringLiteral("showTrayIconSwitch"));
    if (applyButton == nullptr || showTraySwitch == nullptr)
    {
        qCritical() << "Zero-profile SettingWindow missing controls";
        delete window;
        return false;
    }

    QStringList appliedIds;
    QObject::connect(window, &SettingWindow::settingsApplied, [&appliedIds](const QString &id)
    {
        appliedIds.append(id);
    });
    showTraySwitch->setChecked(true);
    applyButton->click();
    QApplication::processEvents();

    if (appliedIds.size() != 1 || !appliedIds.first().isEmpty())
    {
        qCritical() << "Zero-profile SettingWindow apply failed";
        delete window;
        return false;
    }

    window->close();
    QApplication::processEvents();
    return true;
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
        && testSettingWindowZeroProfileMode();

    QDir(testConfigDir).removeRecursively();
    return ok ? 0 : 1;
}
