#ifndef SETTINGWINDOW_H
#define SETTINGWINDOW_H

#include <QDialog>
#include <QSettings>
#include "ui_settingwindow.h"
#include "presentation/dialogs/extrasettingwindow/extrasettingwindow.h"
#include "presentation/dialogs/authinfowindow/authinfowindow.h"

namespace Ui
{
    class SettingWindow;
}

class SettingWindow : public QDialog
{
Q_OBJECT

public:
    explicit SettingWindow(
        QWidget *parent = nullptr,
        QSettings *settings = nullptr,
        const QString &profileId = "",
        const QString &displayName = "",
        bool sessionActive = false
    );

    ~SettingWindow() override;

    QString targetProfileId() const;

signals:
    void settingsApplied(const QString &profileId);

private:
    void loadSettings();
    void applySettings();
    void updateSsoAutoLoginControls();
    bool isAuthSettingChanged();
    bool shouldCheckCredential();

    Ui::SettingWindow *ui;

    QSettings *settings;
    QString profileId;

    ExtraSettingWindow *extraSettingWindow = nullptr;
    AuthInfoWindow *authInfoWindow = nullptr;

    QString tcpPortForwarding;
    QString udpPortForwarding;
    QString customDNS;
    QString customProxyDomain;
    QString extraArguments;
};

#endif //SETTINGWINDOW_H
