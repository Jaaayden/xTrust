#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QCloseEvent>
#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QPointer>
#include <QSettings>
#include <QSystemTrayIcon>

#include "application/applicationlogger.h"
#include "application/connectionmanager.h"
#include "application/profileservice.h"
#include "application/systemproxysession.h"
#include "presentation/coordinators/authdialogcoordinator.h"
#include "presentation/dialogs/appsettingswindow/appsettingswindow.h"
#include "presentation/dialogs/settingwindow/settingwindow.h"
#include "presentation/main/mainwindowcoordinator.h"

namespace Ui
{
    class MainWindow;
}

class QActionGroup;
class ApplicationLogFile;
class ConnectionUiController;
class ProfileCardWidget;
class UpdateChecker;

class MainWindow : public QMainWindow
{
Q_OBJECT

public:
    explicit MainWindow(
        ApplicationLogger *logger,
        ApplicationLogFile *logFile,
        QWidget *parent = nullptr
    );

    ~MainWindow() override;

public slots:
    void cleanUpWhenQuit();
    void showAndActivate();
    void handleApplicationReopen();

protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *e) override;
    void changeEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    struct LogRecord
    {
        bool isProfileScoped = false;
        QString profileId;
        QString text;
    };

    bool isPointInDraggableHeader(const QPoint &pos) const;
    void updateInspectorElidedTexts();
    void upgradeAllProfileSettings();
    void upgradeSettingsForProfile(const QString &profileId);

    void clearLog();
    void appendLogRecord(
        bool isProfileScoped,
        const QString &profileId,
        const QString &entry
    );
    void renderFilteredLogs();
    bool matchesLogFilter(const LogRecord &record) const;
    void refreshLogFilterCombo();

    void applyColorScheme(Qt::ColorScheme scheme);
    void rebuildProfileCards();
    void refreshAllProfileCards();
    void refreshProfileCard(const QString &profileId);
    void refreshActiveSummary();
    void refreshInspector();
    void refreshSelectionDependentActions();
    void copyInspectorEndpoint(bool isSocks);

    void showNotification(
        const QString &title,
        const QString &content,
        QSystemTrayIcon::MessageIcon icon = QSystemTrayIcon::MessageIcon::Information
    );

    void updateVersionInfo();
    void setupTrayIcon();
    void refreshTrayMenu();
    void setupProfileMenu();
    void refreshProfileMenu();
    void setupWindowMenu();
    void setupShortcutsAndMenus();
    void applyAppearancePreferences(bool preserveWindowFocus);
    bool isTrayIconVisible() const;
    bool shouldKeepRunningInBackground() const;
    void closeActiveWindow();
    void triggerManualUpdateCheck();
    void finishManualUpdateCheckUi();

    void selectProfile(const QString &profileId);
    void createProfile();
    void openAppSettings();
    void openSettingsForProfile(const QString &profileId);
    void openConfigurationGuideForProfile(const QString &profileId);
    void promptConfigurationGuide(
        const QString &profileId,
        const QString &windowTitle,
        const QString &text
    );
    void promptFirstLaunchGuide();

    void renameProfile(const QString &profileId);
    void deleteProfile(const QString &profileId);
    void setDeviceTrust(const QString &profileId, bool trusted);
    void clearClientDataForProfile(const QString &profileId);

    void gracefullyQuit();

    Ui::MainWindow *ui;
    QSystemTrayIcon *trayIcon = nullptr;
    QMenu *trayMenu = nullptr;
    QAction *trayDisconnectAllAction = nullptr;
    QAction *trayShowAction = nullptr;
    QAction *trayCheckUpdateAction = nullptr;
    QAction *traySettingsAction = nullptr;
    QAction *trayCloseAction = nullptr;
    QAction *toggleSelectedProfileAction = nullptr;
    QAction *disconnectAllAction = nullptr;
    QAction *newProfileAction = nullptr;
    QAction *renameProfileAction = nullptr;
    QAction *deleteProfileAction = nullptr;
    QAction *minimizeWindowAction = nullptr;
    QAction *toggleTrayIconAction = nullptr;
    QAction *toggleDockIconAction = nullptr;
    QActionGroup *profileSelectGroup = nullptr;
    QList<QAction *> profileSelectActions;

    ConnectionManager *connectionManager = nullptr;
    SystemProxySession *systemProxySession = nullptr;
    AuthDialogCoordinator *authenticationDialogs = nullptr;
    ConnectionUiController *connectionUiController = nullptr;
    MainWindowCoordinator *coordinator = nullptr;
    ApplicationLogger *applicationLogger = nullptr;
    ApplicationLogFile *applicationLogFile = nullptr;
    UpdateChecker *updateChecker = nullptr;
    ProfileService *profileService = nullptr;

    QString selectedProfileId;
    QMap<QString, ProfileCardWidget *> profileCards;
    QWidget *emptyStateWidget = nullptr;
    QList<LogRecord> logEntries;
    bool quittingInProgress = false;
    bool hasShownBackgroundHideNotice = false;
    bool manualUpdateCheckPending = false;
    quint64 socksCopyToken = 0;
    quint64 httpCopyToken = 0;
    bool socksEndpointCopied = false;
    bool httpEndpointCopied = false;
    QString inspectorFullProfileName;
    QString inspectorFullServerText;
    bool headerManualDragActive = false;
    QPoint headerManualDragOffset;

    QPointer<AppSettingsWindow> appSettingsWindow;
    QPointer<SettingWindow> settingWindow;
};

#endif //MAINWINDOW_H
