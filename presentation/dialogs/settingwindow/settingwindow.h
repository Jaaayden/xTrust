#ifndef SETTINGWINDOW_H
#define SETTINGWINDOW_H

#include <QDialog>
#include <QList>
#include <QPointer>
#include <QSettings>

class AuthInfoWindow;
class ExtraSettingWindow;
class QAbstractButton;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class ToggleSwitch;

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
    void buildUi(const QString &displayName, bool sessionActive);
    QWidget *createGeneralPage();
    QWidget *createAuthPage();
    QWidget *createNetworkPage();
    QWidget *createDebugPage();
    void applyColorScheme(Qt::ColorScheme scheme);
    void setCurrentTab(int index);

    void loadSettings();
    void applySettings();
    void updateProtocolControls();
    void updateManualAuthControls();
    void updateSsoAutoLoginControls();
    bool isAuthSettingChanged() const;
    bool shouldCheckCredential() const;
    QString selectedProtocol() const;
    QString selectedAuthType() const;

    QSettings *settings = nullptr;
    QString profileId;
    bool hasProfileSettings = false;
    QObject *wheelFilter = nullptr;

    QPointer<ExtraSettingWindow> extraSettingWindow;
    QPointer<AuthInfoWindow> authInfoWindow;

    QList<QPushButton *> segmentButtons;
    QStackedWidget *pageStack = nullptr;

    // General tab — global appearance & behavior
    ToggleSwitch *autoStartSwitch = nullptr;
    ToggleSwitch *silentStartSwitch = nullptr;
    ToggleSwitch *showTrayIconSwitch = nullptr;
    ToggleSwitch *showDockIconSwitch = nullptr;
    QWidget *dockIconRow = nullptr;

    // General tab — profile connection & config
    QWidget *connectionSectionContainer = nullptr;
    QWidget *profileSectionContainer = nullptr;
    ToggleSwitch *connectAfterStartSwitch = nullptr;
    ToggleSwitch *checkUpdateAfterStartSwitch = nullptr;
    ToggleSwitch *autoSetProxySwitch = nullptr;
    ToggleSwitch *suppressProxyOverrideWarningSwitch = nullptr;
    ToggleSwitch *autoReconnectSwitch = nullptr;
    QSpinBox *reconnectTimeSpinBox = nullptr;
    QLineEdit *systemProxyBypassLineEdit = nullptr;
    QLabel *configVersionLabel = nullptr;
    QPushButton *importPushButton = nullptr;
    QPushButton *exportPushButton = nullptr;
    QPushButton *resetDefaultPushButton = nullptr;

    // Auth tab
    QPushButton *atrustSegmentButton = nullptr;
    QPushButton *easyconnectSegmentButton = nullptr;
    QFrame *atrustAuthCard = nullptr;
    QFrame *ssoAutoLoginCard = nullptr;
    QFrame *certCard = nullptr;
    QPushButton *authSelectPushButton = nullptr;
    ToggleSwitch *manualConfigSwitch = nullptr;
    QComboBox *authTypeComboBox = nullptr;
    QLineEdit *loginDomainLineEdit = nullptr;
    QLineEdit *loginUrlLineEdit = nullptr;
    QLineEdit *countryCodeLineEdit = nullptr;
    QLineEdit *phoneNumberLineEdit = nullptr;
    QLineEdit *usernameLineEdit = nullptr;
    QLineEdit *passwordLineEdit = nullptr;
    QPushButton *passwordRevealButton = nullptr;
    QLineEdit *totpSecretLineEdit = nullptr;
    QPushButton *totpRevealButton = nullptr;
    ToggleSwitch *credentialsAsArgumentsSwitch = nullptr;
    ToggleSwitch *ssoAutoLoginSwitch = nullptr;
    ToggleSwitch *ssoSilentAutoLoginSwitch = nullptr;
    QLineEdit *certFileLineEdit = nullptr;
    QPushButton *certFileBrowseButton = nullptr;
    QLineEdit *certPasswordLineEdit = nullptr;
    QPushButton *certPasswordRevealButton = nullptr;

    // Network & Advanced tab
    QLineEdit *serverAddressLineEdit = nullptr;
    QSpinBox *serverPortSpinBox = nullptr;
    ToggleSwitch *dnsAutoSwitch = nullptr;
    QLineEdit *dnsLineEdit = nullptr;
    QLineEdit *secondaryDnsLineEdit = nullptr;
    QLineEdit *localDnsServerLineEdit = nullptr;
    QLineEdit *dnsServerBindLineEdit = nullptr;
    QSpinBox *dnsTTLSpinBox = nullptr;
    QSpinBox *socks5PortSpinBox = nullptr;
    QSpinBox *httpPortSpinBox = nullptr;
    ToggleSwitch *outsideAccessSwitch = nullptr;
    ToggleSwitch *keepAliveSwitch = nullptr;
    QLineEdit *keepAliveUrlLineEdit = nullptr;
    ToggleSwitch *multiLineSwitch = nullptr;
    QSpinBox *updateBestNodesIntervalSpinBox = nullptr;
    QLineEdit *shadowsocksUrlLineEdit = nullptr;
    QLineEdit *dialDirectProxyLineEdit = nullptr;
    QLineEdit *bindInterfaceLineEdit = nullptr;
    ToggleSwitch *autoDetectInterfaceSwitch = nullptr;
    ToggleSwitch *tunSwitch = nullptr;
    ToggleSwitch *routeSwitch = nullptr;
    ToggleSwitch *dnsHijackSwitch = nullptr;
    ToggleSwitch *fakeIPSwitch = nullptr;
    ToggleSwitch *tcpTunnelModeSwitch = nullptr;
    ToggleSwitch *proxyAllSwitch = nullptr;
    ToggleSwitch *skipDomainResourceSwitch = nullptr;
    ToggleSwitch *disableServerConfigSwitch = nullptr;
    ToggleSwitch *disableDNSSwitch = nullptr;
    ToggleSwitch *zjuDefaultSwitch = nullptr;
    QPushButton *portForwardingPushButton = nullptr;

    // Debug tab
    ToggleSwitch *detailedDebugSwitch = nullptr;
    ToggleSwitch *debugPcapSwitch = nullptr;
    ToggleSwitch *debugTlsLogSwitch = nullptr;
    QPushButton *openLogDirectoryPushButton = nullptr;

    // Footer
    QPushButton *cancelButton = nullptr;
    QPushButton *applyButton = nullptr;
    QPushButton *okButton = nullptr;

    QString tcpPortForwarding;
    QString udpPortForwarding;
    QString customDNS;
    QString customProxyDomain;
    QString extraArguments;
};

#endif // SETTINGWINDOW_H
