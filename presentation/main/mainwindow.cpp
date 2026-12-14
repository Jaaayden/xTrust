#include <QAbstractButton>
#include <QActionGroup>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDebug>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QFrame>
#include <QGuiApplication>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMargins>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleHints>
#include <QSysInfo>
#include <QTimer>
#include <QWindow>

#include <functional>

#include "mainwindow.h"

#include "application/applicationconstants.h"
#include "application/applicationlogger.h"
#include "application/commandlineoptions.h"
#include "application/settingsmigrator.h"
#include "infrastructure/coreprocess/devicetrust.h"
#include "infrastructure/logging/applicationlogfile.h"
#include "infrastructure/platform/macappintegration.h"
#include "infrastructure/settings/profilemanager.h"
#include "infrastructure/storage/applicationpaths.h"
#include "infrastructure/update/updatechecker.h"
#include "presentation/coordinators/connectionuicontroller.h"
#include "presentation/dialogs/configurationguidedialog/configurationguidedialog.h"
#include "presentation/dialogs/updatedialog/updatedialog.h"
#include "presentation/main/profilecardwidget.h"
#include "presentation/platform/unifiedheaderhittest.h"
#include "presentation/presentationhelpers.h"
#include "ui_mainwindow.h"

namespace
{
bool appendStyleSheet(const QString &path, QString &styleSheet)
{
    QFile styleFile(path);
    if (!styleFile.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        qWarning().noquote() << "无法加载样式资源：" << path;
        return false;
    }

    styleSheet.append(QString::fromUtf8(styleFile.readAll()));
    styleSheet.append('\n');
    return true;
}

QString trayStateMarker(ConnectionState state)
{
    switch (state)
    {
    case ConnectionState::Running:
        return QStringLiteral("●");
    case ConnectionState::Starting:
    case ConnectionState::Reconnecting:
    case ConnectionState::Stopping:
        return QStringLiteral("◐");
    case ConnectionState::Degraded:
    case ConnectionState::Interrupted:
    case ConnectionState::Failed:
        return QStringLiteral("▲");
    case ConnectionState::Disconnected:
        return QStringLiteral("○");
    }
    return QStringLiteral("○");
}

QString connectionStateProperty(ConnectionState state)
{
    switch (state)
    {
    case ConnectionState::Disconnected:
        return QStringLiteral("disconnected");
    case ConnectionState::Starting:
        return QStringLiteral("starting");
    case ConnectionState::Running:
        return QStringLiteral("running");
    case ConnectionState::Degraded:
        return QStringLiteral("degraded");
    case ConnectionState::Stopping:
        return QStringLiteral("stopping");
    case ConnectionState::Reconnecting:
        return QStringLiteral("reconnecting");
    case ConnectionState::Interrupted:
    case ConnectionState::Failed:
        return QStringLiteral("failed");
    }
    return QStringLiteral("disconnected");
}

QString inspectorStatusText(ConnectionState state, bool systemProxyOwner)
{
    switch (state)
    {
    case ConnectionState::Disconnected:
        return QStringLiteral("未连接");
    case ConnectionState::Starting:
        return QStringLiteral("连接中...");
    case ConnectionState::Running:
        return systemProxyOwner
            ? QStringLiteral("已连接 · 系统代理")
            : QStringLiteral("已连接");
    case ConnectionState::Degraded:
        return QStringLiteral("连接异常（隧道不可用）");
    case ConnectionState::Stopping:
        return QStringLiteral("断开中...");
    case ConnectionState::Reconnecting:
        return QStringLiteral("重连中...");
    case ConnectionState::Interrupted:
        return QStringLiteral("已中断");
    case ConnectionState::Failed:
        return QStringLiteral("连接失败");
    }
    return QStringLiteral("未连接");
}

void repolishWidget(QWidget *widget)
{
    if (widget == nullptr)
    {
        return;
    }
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

void openUpdatePrompt(
    QWidget *parent,
    const QString &currentVersion,
    const ReleaseInfo &releaseInfo,
    const std::function<void()> &onInstallAndRestart
)
{
    static QPointer<UpdateDialog> activeDialog;
    if (activeDialog != nullptr)
    {
        if (activeDialog->isMinimized())
        {
            activeDialog->setWindowState(activeDialog->windowState() & ~Qt::WindowMinimized);
        }
        activeDialog->show();
        activeDialog->raise();
        activeDialog->activateWindow();
#ifdef Q_OS_MACOS
        MacAppIntegration::activateApplication();
#endif
        return;
    }

    auto *dialog = new UpdateDialog(currentVersion, releaseInfo, parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::ApplicationModal);
    QObject::connect(
        dialog,
        &UpdateDialog::installAndRestartRequested,
        parent,
        onInstallAndRestart
    );
    activeDialog = dialog;
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
#ifdef Q_OS_MACOS
    MacAppIntegration::activateApplication();
#endif
}

void assignMenuShortcut(
    QAction *action,
    const QKeySequence &preferred,
    const QKeySequence &fallback = {}
)
{
    if (action == nullptr)
    {
        return;
    }

    const QKeySequence sequence = !preferred.isEmpty() ? preferred : fallback;
    if (!sequence.isEmpty())
    {
        action->setShortcut(sequence);
    }
}
}

MainWindow::MainWindow(
    ApplicationLogger *logger,
    ApplicationLogFile *logFile,
    QWidget *parent
) :
    QMainWindow(parent),
    ui(new Ui::MainWindow),
    applicationLogger(logger),
    applicationLogFile(logFile)
{
    const QString overrideConfigPath =
        CommandLineOptions::value(QCoreApplication::arguments(), "--config-path");
    coordinator = new MainWindowCoordinator(this, overrideConfigPath, this);
    profileService = coordinator->profiles();
    selectedProfileId = profileService->currentProfileId();

    QSettings *initialSettings = profileService->settingsFor(selectedProfileId);
    const bool isFirstLaunch =
        initialSettings != nullptr && !initialSettings->contains("Common/ConfigVersion");
    upgradeAllProfileSettings();

    ui->setupUi(this);
    ui->inspectorProfileNameLabel->setMinimumWidth(0);
    ui->inspectorServerLabel->setMinimumWidth(0);
#ifdef Q_OS_MACOS
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    setWindowFlag(Qt::ExpandedClientAreaHint, true);
    setWindowFlag(Qt::NoTitleBarBackgroundHint, true);
    ui->pageLayout->setContentsMargins(18, 4, 18, 18);
#else
    ui->pageLayout->setContentsMargins(18, 32, 18, 18);
#endif
    MacAppIntegration::configureUnifiedTitleBar(
        this,
        [this](const QPoint &pos) { return isPointInDraggableHeader(pos); }
    );
#endif
    ui->logPlainTextEdit->setFont(
        QFontDatabase::systemFont(QFontDatabase::FixedFont)
    );

    QStyleHints *styleHints = QGuiApplication::styleHints();
    applyColorScheme(styleHints->colorScheme());
    connect(styleHints, &QStyleHints::colorSchemeChanged,
            this, &MainWindow::applyColorScheme);

    authenticationDialogs = coordinator->authenticationDialogs();
    connectionManager = coordinator->connections();
    systemProxySession = coordinator->systemProxy();
    updateChecker = coordinator->updates();

    connect(updateChecker, &UpdateChecker::versionInfoChanged, this,
            [this](const VersionInfo &) { updateVersionInfo(); });
    connect(updateChecker, &UpdateChecker::checkFailed, this,
            [this](UpdateComponent component, const QString &reason)
            {
                const QString componentName =
                    component == UpdateComponent::Ui ? QStringLiteral("UI") : QStringLiteral("核心");
                ui->versionLabel->setToolTip(
                    ui->versionLabel->toolTip()
                    + "\n检查" + componentName + "更新失败"
                );
                if (component == UpdateComponent::Ui)
                {
                    finishManualUpdateCheckUi();
                    if (manualUpdateCheckPending)
                    {
                        manualUpdateCheckPending = false;
                        QMessageBox::warning(
                            this,
                            QStringLiteral("检查更新失败"),
                            QStringLiteral("检查新版本失败：%1").arg(reason)
                        );
                    }
                }
            });
    connect(updateChecker, &UpdateChecker::uiUpToDate, this,
            [this](const QString &currentVersion, const QString &)
            {
                finishManualUpdateCheckUi();
                if (manualUpdateCheckPending)
                {
                    manualUpdateCheckPending = false;
                    QMessageBox::information(
                        this,
                        QStringLiteral("检查更新"),
                        QStringLiteral("当前已是最新版本（%1）。").arg(currentVersion)
                    );
                }
            });
    connect(updateChecker, &UpdateChecker::uiReleaseAvailable, this,
            [this](const ReleaseInfo &releaseInfo)
            {
                finishManualUpdateCheckUi();
                manualUpdateCheckPending = false;
                openUpdatePrompt(
                    this,
                    updateChecker->versionInfo().uiVersion,
                    releaseInfo,
                    [this]() { gracefullyQuit(); }
                );
            });

    connect(applicationLogger, &ApplicationLogger::taggedEntryAdded, this,
            &MainWindow::appendLogRecord);

    connect(systemProxySession, &SystemProxySession::busyChanged, this,
            [this](bool busy)
            {
                ui->disableProxyAction->setEnabled(!busy);
                refreshAllProfileCards();
                refreshInspector();
                refreshSelectionDependentActions();
            });
    connect(systemProxySession, &SystemProxySession::enabledChanged, this,
            [this](bool)
            {
                refreshAllProfileCards();
                refreshInspector();
                refreshSelectionDependentActions();
            });
    connect(coordinator, &MainWindowCoordinator::systemProxyOwnerChanged, this,
            [this](const std::optional<QString> &)
            {
                refreshAllProfileCards();
                refreshInspector();
                refreshSelectionDependentActions();
            });

    connect(connectionManager, &ConnectionManager::stateChanged, this,
            [this](const QString &profileId, ConnectionState)
            {
                refreshProfileCard(profileId);
                refreshActiveSummary();
                refreshTrayMenu();
                refreshProfileMenu();
                refreshInspector();
            });
    connect(connectionManager, &ConnectionManager::finished, this,
            [this](const QString &profileId, CoreError)
            {
                refreshProfileCard(profileId);
                refreshActiveSummary();
                refreshTrayMenu();
                refreshProfileMenu();
                refreshInspector();
                if (quittingInProgress && !connectionManager->hasAnyActiveSession())
                {
                    QApplication::quit();
                }
            });

    connect(profileService, &ProfileService::profilesChanged, this,
            [this]()
            {
                rebuildProfileCards();
                refreshLogFilterCombo();
                refreshProfileMenu();
                refreshTrayMenu();
                if (appSettingsWindow != nullptr)
                {
                    appSettingsWindow->refreshProfilesList();
                }
            });

#ifndef Q_OS_MACOS
    setWindowIcon(QIcon(QStringLiteral(":/resource/icon.png")));
#endif
    ui->applicationNameLabel->setText(QApplication::applicationDisplayName());

    setupTrayIcon();
    setupProfileMenu();
    setupWindowMenu();
    setupShortcutsAndMenus();
    applyAppearancePreferences(false);
    refreshLogFilterCombo();
    rebuildProfileCards();
    updateVersionInfo();

    connect(ui->logFilterComboBox, &QComboBox::currentIndexChanged, this,
            [this](int) { renderFilteredLogs(); });

    // 文件-退出
    connect(ui->exitAction, &QAction::triggered, this, &MainWindow::gracefullyQuit);

    // 顶部按钮 & Inspector 快捷按钮绑定
    connect(ui->newProfilePushButton, &QPushButton::clicked,
            this, &MainWindow::createProfile);
    connect(ui->appSettingsPushButton, &QPushButton::clicked,
            this, &MainWindow::openAppSettings);
    connect(ui->settingAction, &QAction::triggered,
            this, &MainWindow::openAppSettings);
    connect(ui->profileSettingAction, &QAction::triggered, this,
            [this]() { openSettingsForProfile(selectedProfileId); });
    connect(ui->inspectorSettingsButton, &QPushButton::clicked,
            ui->profileSettingAction, &QAction::trigger);
    connect(ui->inspectorGuideButton, &QPushButton::clicked,
            ui->configurationGuideAction, &QAction::trigger);
    connect(ui->inspectorSystemProxyButton, &QPushButton::clicked, this,
            [this]()
            {
                if (!selectedProfileId.isEmpty())
                {
                    connectionUiController->toggleSystemProxy(selectedProfileId);
                }
            });
    connect(ui->inspectorSocksChip, &QPushButton::clicked, this,
            [this]() { copyInspectorEndpoint(true); });
    connect(ui->inspectorHttpChip, &QPushButton::clicked, this,
            [this]() { copyInspectorEndpoint(false); });
    connect(ui->openLogPushButton, &QPushButton::clicked,
            ui->openLogAction, &QAction::trigger);
    connect(ui->disconnectAllPushButton, &QPushButton::clicked, this,
            [this]() { connectionUiController->disconnectAll(); });

    // 文件-打开日志文件
    connect(ui->openLogAction, &QAction::triggered, this,
            [this]()
            {
                const QString logFilePath = applicationLogFile->filePath();
                QFileInfo logFileInfo(logFilePath);

                if (logFileInfo.exists())
                {
                    QDesktopServices::openUrl(QUrl::fromLocalFile(logFilePath));
                }
                else
                {
                    QMessageBox::warning(this, "日志文件", "日志文件创建失败。");
                }
            });

    // 文件-清除系统代理
    connect(ui->disableProxyAction, &QAction::triggered, this,
            [this]()
            {
                QMessageBox messageBox(this);
                messageBox.setWindowTitle("清理系统代理");
                messageBox.setText("是否清理系统代理？");

                messageBox.addButton(QMessageBox::Yes)->setText("是");
                messageBox.addButton(QMessageBox::No)->setText("否");
                messageBox.setDefaultButton(QMessageBox::Yes);

                if (messageBox.exec() == QMessageBox::No)
                {
                    return;
                }

                connect(systemProxySession, &SystemProxySession::operationFinished, this,
                        [this](bool enabled)
                        {
                            if (!enabled)
                            {
                                qInfo().noquote() << "已清理系统代理设置";
                            }
                        },
                        Qt::SingleShotConnection);
                systemProxySession->disable();
            });

    // 文件-清理登录数据
    connect(ui->clearClientDataAction, &QAction::triggered, this,
            [this]() { clearClientDataForProfile(selectedProfileId); });

    // 文件-设置授信设备
    connect(ui->trustDeviceAction, &QAction::triggered, this,
            [this]() { setDeviceTrust(selectedProfileId, true); });

    // 文件-取消授信设备
    connect(ui->untrustDeviceAction, &QAction::triggered, this,
            [this]() { setDeviceTrust(selectedProfileId, false); });

    // 帮助-检查更新
    connect(ui->checkUpdateAction, &QAction::triggered,
            this, &MainWindow::triggerManualUpdateCheck);
    connect(ui->checkUpdatePushButton, &QPushButton::clicked,
            this, &MainWindow::triggerManualUpdateCheck);

    // 帮助-项目主页
    connect(ui->projectAction, &QAction::triggered, this,
            []()
            {
                QDesktopServices::openUrl(QUrl(
                    "https://github.com/" + ApplicationConstants::RepositoryName
                ));
            });

    // 帮助-关于本软件
    connect(ui->aboutAction, &QAction::triggered, this,
            [this]()
            {
                PresentationHelpers::showAboutDialog(this);
            });

    // 复制日志
    connect(ui->copyLogPushButton, &QPushButton::clicked, this,
            [this]()
            {
                auto logText = ui->logPlainTextEdit->toPlainText();
                QApplication::clipboard()->setText(logText);
            }
    );

    // 清空日志
    connect(ui->clearLogPushButton, &QPushButton::clicked, this,
            [this]()
            {
                logEntries.clear();
                ui->logPlainTextEdit->clear();
            }
    );

    clearLog();
    connectionUiController = new ConnectionUiController(
        this,
        profileService,
        connectionManager,
        systemProxySession,
        authenticationDialogs,
        applicationLogger,
        [this]() { return coordinator->systemProxyOwnerProfileId(); },
        [this](const std::optional<QString> &owner)
        {
            coordinator->setSystemProxyOwnerProfileId(owner);
        },
        [this](
            const QString &title,
            const QString &content,
            QSystemTrayIcon::MessageIcon icon
        )
        {
            showNotification(title, content, icon);
        },
        this
    );

    const bool forceConnect = qApp->arguments().contains("--connect");
    connectionUiController->connectAutoStartProfiles(forceConnect, selectedProfileId);

    const bool shouldCheckUpdate = ProfileManager().checkUpdateAfterStartEnabled();
    if (shouldCheckUpdate)
    {
        QTimer::singleShot(0, this, [this]()
        {
            if (updateChecker != nullptr)
            {
                updateChecker->check();
            }
        });
    }
    else
    {
        updateChecker->markDisabled();
    }

    if (!profileService->silentStartEnabled())
    {
        showAndActivate();
        if (isFirstLaunch)
        {
            QTimer::singleShot(
                0,
                this,
                &MainWindow::promptFirstLaunchGuide
            );
        }
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (quittingInProgress)
    {
        event->accept();
        return;
    }

    if (shouldKeepRunningInBackground())
    {
        event->ignore();
        hide();
#ifdef Q_OS_MACOS
        const ProfileManager profileManager;
        if (!profileManager.showDockIconEnabled())
        {
            MacAppIntegration::setDockIconVisible(false, false);
        }
#endif
        if (!hasShownBackgroundHideNotice
            && connectionManager != nullptr
            && connectionManager->hasAnyActiveSession()
            && isTrayIconVisible())
        {
            hasShownBackgroundHideNotice = true;
            showNotification(
                "xTrust",
                "仍有 VPN 连接在后台运行，可从顶部菜单栏 / 系统托盘重新打开窗口。",
                QSystemTrayIcon::MessageIcon::Information
            );
        }
        return;
    }

    if (connectionManager != nullptr && connectionManager->hasAnyActiveSession())
    {
        QMessageBox confirmBox(this);
        confirmBox.setWindowTitle(QStringLiteral("确认退出"));
        confirmBox.setText(QStringLiteral("当前仍有 VPN 连接在运行，且已关闭托盘图标。"));
        confirmBox.setInformativeText(QStringLiteral("关闭窗口将断开所有连接并退出 xTrust，是否继续？"));
        QPushButton *quitButton =
            confirmBox.addButton(QStringLiteral("断开并退出"), QMessageBox::AcceptRole);
        confirmBox.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
        confirmBox.setDefaultButton(quitButton);
        confirmBox.exec();

        event->ignore();
        if (confirmBox.clickedButton() == quitButton)
        {
            gracefullyQuit();
        }
        return;
    }

    event->accept();
    gracefullyQuit();
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
#ifdef Q_OS_MACOS
    MacAppIntegration::configureUnifiedTitleBar(this);
#endif
    updateInspectorElidedTexts();
    QTimer::singleShot(0, this, &MainWindow::updateInspectorElidedTexts);
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    updateInspectorElidedTexts();
}

bool MainWindow::isPointInDraggableHeader(const QPoint &pos) const
{
    if (ui == nullptr || ui->centralWidget == nullptr || ui->headerLayout == nullptr)
    {
        return false;
    }

    return isPointInUnifiedDraggableHeader(
        this,
        ui->centralWidget,
        ui->headerLayout->geometry(),
        pos,
        8
    );
}

void MainWindow::mousePressEvent(QMouseEvent *event)
{
#ifdef Q_OS_MACOS
    if (event != nullptr
        && event->button() == Qt::LeftButton
        && isPointInDraggableHeader(event->position().toPoint()))
    {
        headerManualDragActive = true;
        headerManualDragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
        return;
    }
#endif
    QMainWindow::mousePressEvent(event);
}

void MainWindow::mouseMoveEvent(QMouseEvent *event)
{
#ifdef Q_OS_MACOS
    if (headerManualDragActive && event != nullptr)
    {
        if ((event->buttons() & Qt::LeftButton) == 0)
        {
            headerManualDragActive = false;
        }
        else
        {
            move(event->globalPosition().toPoint() - headerManualDragOffset);
            event->accept();
            return;
        }
    }
#endif
    QMainWindow::mouseMoveEvent(event);
}

void MainWindow::mouseReleaseEvent(QMouseEvent *event)
{
#ifdef Q_OS_MACOS
    if (headerManualDragActive && event != nullptr && event->button() == Qt::LeftButton)
    {
        headerManualDragActive = false;
        event->accept();
        return;
    }
#endif
    QMainWindow::mouseReleaseEvent(event);
}

void MainWindow::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::WindowStateChange)
    {
        auto *stateChangeEvent = static_cast<QWindowStateChangeEvent *>(event);
        if (windowState().testFlag(Qt::WindowMinimized)
            && !(stateChangeEvent->oldState() & Qt::WindowMinimized))
        {
#ifndef Q_OS_MACOS
            if (ProfileManager().showTrayIconEnabled())
            {
                event->ignore();
                hide();
                if (!hasShownBackgroundHideNotice
                    && trayIcon != nullptr
                    && trayIcon->isVisible())
                {
                    hasShownBackgroundHideNotice = true;
                    showNotification(
                        "xTrust",
                        "程序已最小化到系统托盘，单击图标可恢复窗口。",
                        QSystemTrayIcon::MessageIcon::Information
                    );
                }
                return;
            }
#endif
        }
    }

    QMainWindow::changeEvent(event);
}

void MainWindow::clearLog()
{
    logEntries.clear();
    ui->logPlainTextEdit->clear();

    const QString welcome =
        "欢迎使用 " + QApplication::applicationDisplayName() + "\n"
        "当前版本：" + QApplication::applicationVersion() + "\n"
        "系统版本：" + QSysInfo::prettyProductName() + "\n"
        "已加载配置数：" + QString::number(profileService->allProfileIds().size()) + "\n";
    appendLogRecord(false, {}, welcome);
}

void MainWindow::appendLogRecord(
    bool isProfileScoped,
    const QString &profileId,
    const QString &entry
)
{
    static constexpr int MaxStoredLogEntries = 1500;
    const LogRecord record{isProfileScoped, profileId, entry};
    logEntries.append(record);
    if (logEntries.size() > MaxStoredLogEntries)
    {
        logEntries.removeFirst();
    }

    if (matchesLogFilter(record))
    {
        ui->logPlainTextEdit->appendPlainText(entry);
    }
}

bool MainWindow::matchesLogFilter(const LogRecord &record) const
{
    const QVariant filterData = ui->logFilterComboBox->currentData();
    if (!filterData.isValid())
    {
        return true;
    }
    return record.isProfileScoped && record.profileId == filterData.toString();
}

void MainWindow::renderFilteredLogs()
{
    QStringList matchingEntries;
    matchingEntries.reserve(logEntries.size());
    for (const LogRecord &record : logEntries)
    {
        if (matchesLogFilter(record))
        {
            matchingEntries.append(record.text);
        }
    }
    ui->logPlainTextEdit->setPlainText(matchingEntries.join('\n'));
    if (QScrollBar *scrollBar = ui->logPlainTextEdit->verticalScrollBar())
    {
        scrollBar->setValue(scrollBar->maximum());
    }
}

void MainWindow::refreshLogFilterCombo()
{
    if (ui->logFilterComboBox == nullptr)
    {
        return;
    }

    const QVariant previousSelection = ui->logFilterComboBox->currentData();
    ui->logFilterComboBox->blockSignals(true);
    ui->logFilterComboBox->clear();
    ui->logFilterComboBox->addItem(QStringLiteral("全部日志"), QVariant());

    for (const QString &profileId : profileService->allProfileIds())
    {
        ui->logFilterComboBox->addItem(
            profileService->displayName(profileId),
            QVariant(profileId)
        );
    }

    int targetIndex = 0;
    if (previousSelection.isValid())
    {
        const int matched = ui->logFilterComboBox->findData(previousSelection);
        if (matched >= 0)
        {
            targetIndex = matched;
        }
    }
    ui->logFilterComboBox->setCurrentIndex(targetIndex);
    ui->logFilterComboBox->blockSignals(false);
    renderFilteredLogs();
}

void MainWindow::applyColorScheme(Qt::ColorScheme scheme)
{
    const QString themePath = scheme == Qt::ColorScheme::Dark
        ? QStringLiteral(":/resource/mainwindow-dark.qss")
        : QStringLiteral(":/resource/mainwindow-light.qss");

    QString styleSheet;
    if (!appendStyleSheet(QStringLiteral(":/resource/mainwindow.qss"), styleSheet)
        || !appendStyleSheet(themePath, styleSheet))
    {
        return;
    }

    QString monoFamily = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    monoFamily.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    monoFamily.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    styleSheet.replace(QStringLiteral("__MONO_FONT__"), monoFamily);

    setStyleSheet(styleSheet);
}

void MainWindow::rebuildProfileCards()
{
    for (auto it = profileCards.begin(); it != profileCards.end(); ++it)
    {
        ui->profileListLayout->removeWidget(it.value());
        it.value()->deleteLater();
    }
    profileCards.clear();

    if (emptyStateWidget != nullptr)
    {
        ui->profileListLayout->removeWidget(emptyStateWidget);
        emptyStateWidget->deleteLater();
        emptyStateWidget = nullptr;
    }

    const QStringList allIds = profileService->allProfileIds();
    if (allIds.isEmpty())
    {
        selectedProfileId.clear();

        auto *emptyFrame = new QFrame(ui->profileScrollContents);
        emptyFrame->setObjectName(QStringLiteral("emptyProfileState"));
        emptyFrame->setFrameShape(QFrame::StyledPanel);

        auto *emptyLayout = new QVBoxLayout(emptyFrame);
        emptyLayout->setContentsMargins(20, 28, 20, 28);
        emptyLayout->setSpacing(10);
        emptyLayout->setAlignment(Qt::AlignCenter);

        auto *titleLabel = new QLabel(QStringLiteral("暂无 VPN 配置"), emptyFrame);
        titleLabel->setObjectName(QStringLiteral("emptyProfileTitleLabel"));
        titleLabel->setAlignment(Qt::AlignCenter);

        auto *descLabel = new QLabel(
            QStringLiteral("还没有任何 VPN 配置，点击下方按钮新建一个配置即可开始连接。"),
            emptyFrame
        );
        descLabel->setObjectName(QStringLiteral("emptyProfileDescLabel"));
        descLabel->setAlignment(Qt::AlignCenter);
        descLabel->setWordWrap(true);

        auto *createButton = new QPushButton(QStringLiteral("+ 新建配置"), emptyFrame);
        createButton->setObjectName(QStringLiteral("emptyProfileCreateButton"));
        createButton->setCursor(Qt::PointingHandCursor);
        connect(createButton, &QPushButton::clicked, this, &MainWindow::createProfile);

        emptyLayout->addWidget(titleLabel);
        emptyLayout->addWidget(descLabel);
        emptyLayout->addSpacing(4);
        emptyLayout->addWidget(createButton, 0, Qt::AlignCenter);

        ui->profileListLayout->insertWidget(0, emptyFrame);
        emptyStateWidget = emptyFrame;
    }
    else
    {
        if (!allIds.contains(selectedProfileId))
        {
            selectedProfileId = allIds.first();
        }

        int insertIndex = 0;
        for (const QString &profileId : allIds)
        {
            auto *card = new ProfileCardWidget(ui->profileScrollContents);
            connect(card, &ProfileCardWidget::selectedRequested,
                    this, &MainWindow::selectProfile);
            connect(card, &ProfileCardWidget::toggleConnectionRequested, this,
                    [this](const QString &id)
                    {
                        connectionUiController->toggleProfile(id);
                    });
            connect(card, &ProfileCardWidget::openSettingsRequested,
                    this, &MainWindow::openSettingsForProfile);
            connect(card, &ProfileCardWidget::openGuideRequested,
                    this, &MainWindow::openConfigurationGuideForProfile);
            connect(card, &ProfileCardWidget::toggleSystemProxyRequested, this,
                    [this](const QString &id)
                    {
                        connectionUiController->toggleSystemProxy(id);
                    });
            connect(card, &ProfileCardWidget::trustDeviceRequested, this,
                    [this](const QString &id) { setDeviceTrust(id, true); });
            connect(card, &ProfileCardWidget::untrustDeviceRequested, this,
                    [this](const QString &id) { setDeviceTrust(id, false); });
            connect(card, &ProfileCardWidget::clearClientDataRequested,
                    this, &MainWindow::clearClientDataForProfile);
            connect(card, &ProfileCardWidget::renameRequested,
                    this, &MainWindow::renameProfile);
            connect(card, &ProfileCardWidget::deleteRequested,
                    this, &MainWindow::deleteProfile);

            ui->profileListLayout->insertWidget(insertIndex++, card);
            profileCards.insert(profileId, card);
        }
    }

    refreshAllProfileCards();
    refreshActiveSummary();
    refreshSelectionDependentActions();
    refreshInspector();
}

void MainWindow::refreshAllProfileCards()
{
    for (auto it = profileCards.cbegin(); it != profileCards.cend(); ++it)
    {
        refreshProfileCard(it.key());
    }
}

void MainWindow::refreshProfileCard(const QString &profileId)
{
    ProfileCardWidget *card = profileCards.value(profileId, nullptr);
    if (card == nullptr)
    {
        return;
    }

    QSettings *profileSettings = profileService->settingsFor(profileId);
    const QString protocolSetting = profileSettings != nullptr
        ? profileSettings->value("VPN/Protocol", "atrust").toString()
        : QStringLiteral("atrust");
    const QString protocolLabel = protocolSetting.compare("atrust", Qt::CaseInsensitive) == 0
        ? QStringLiteral("aTrust")
        : QStringLiteral("EasyConnect");

    const std::optional<QString> proxyOwner = coordinator->systemProxyOwnerProfileId();
    const bool ownsSystemProxy =
        systemProxySession->isEnabled()
        && proxyOwner.has_value()
        && *proxyOwner == profileId;

    const bool isManaged =
        !profileId.isEmpty()
        && !(profileService->usesOverrideConfiguration() && profileId == profileService->currentProfileId());

    ProfileCardViewModel viewModel;
    viewModel.profileId = profileId;
    viewModel.displayName = profileService->displayName(profileId);
    viewModel.protocolLabel = protocolLabel;
    viewModel.serverAddress = profileSettings != nullptr
        ? profileSettings->value("VPN/ServerAddress").toString()
        : QString();
    viewModel.socksPort = profileSettings != nullptr
        ? profileSettings->value("VPN/SOCKS5Port").toInt()
        : 0;
    viewModel.httpPort = profileSettings != nullptr
        ? profileSettings->value("VPN/HTTPPort").toInt()
        : 0;
    viewModel.autoConnect = profileSettings != nullptr
        && profileSettings->value("Common/ConnectAfterStart", false).toBool();
    viewModel.tunEnabled = profileSettings != nullptr
        && profileSettings->value("VPN/TUNMode", false).toBool();
    viewModel.systemProxyOwner = ownsSystemProxy;
    viewModel.systemProxyBusy = systemProxySession->isBusy();
    viewModel.selected = (profileId == selectedProfileId);
    viewModel.canManage = isManaged;
    viewModel.state = connectionManager->state(profileId);

    card->setViewModel(viewModel);
}

void MainWindow::refreshActiveSummary()
{
    const QStringList activeIds = connectionManager->activeProfileIds();
    int runningCount = 0;
    int degradedCount = 0;
    for (const QString &id : activeIds)
    {
        const ConnectionState st = connectionManager->state(id);
        if (st == ConnectionState::Running)
        {
            ++runningCount;
        }
        else if (st == ConnectionState::Degraded)
        {
            ++degradedCount;
        }
    }

    const int totalProfiles = profileService->allProfileIds().size();
    ui->profileCountLabel->setText(QString::number(totalProfiles));

    QString globalStateProp = QStringLiteral("idle");
    if (activeIds.isEmpty())
    {
        ui->activeSummaryLabel->setText(QStringLiteral("待机中"));
    }
    else if (runningCount == activeIds.size())
    {
        ui->activeSummaryLabel->setText(
            QStringLiteral("%1 个已连接").arg(runningCount)
        );
        globalStateProp = QStringLiteral("running");
    }
    else if (degradedCount > 0 && runningCount > 0)
    {
        ui->activeSummaryLabel->setText(
            QStringLiteral("%1 个已连接 · %2 个异常").arg(runningCount).arg(degradedCount)
        );
        globalStateProp = QStringLiteral("connecting");
    }
    else if (degradedCount > 0)
    {
        ui->activeSummaryLabel->setText(
            QStringLiteral("%1 个连接异常").arg(degradedCount)
        );
        globalStateProp = QStringLiteral("connecting");
    }
    else if (runningCount > 0)
    {
        ui->activeSummaryLabel->setText(
            QStringLiteral("%1 个已连接 · 连接中").arg(runningCount)
        );
        globalStateProp = QStringLiteral("connecting");
    }
    else
    {
        ui->activeSummaryLabel->setText(
            QStringLiteral("正在连接 (%1)").arg(activeIds.size())
        );
        globalStateProp = QStringLiteral("connecting");
    }

    ui->globalStatusPill->setProperty("connectionState", globalStateProp);
    ui->globalStatusDot->setProperty("connectionState", globalStateProp);
    ui->activeSummaryLabel->setProperty("connectionState", globalStateProp);
    repolishWidget(ui->globalStatusPill);
    repolishWidget(ui->globalStatusDot);
    repolishWidget(ui->activeSummaryLabel);

    ui->disconnectAllPushButton->setEnabled(!activeIds.isEmpty());

    const QString trayTooltip = QStringLiteral("%1 — %2")
        .arg(QApplication::applicationName(), ui->activeSummaryLabel->text());
#ifdef Q_OS_MACOS
    MacAppIntegration::setStatusBarItemTooltip(trayTooltip);
#else
    if (trayIcon != nullptr)
    {
        trayIcon->setToolTip(trayTooltip);
    }
#endif
}

void MainWindow::refreshInspector()
{
    QSettings *profileSettings =
        !selectedProfileId.isEmpty() ? profileService->settingsFor(selectedProfileId) : nullptr;
    const bool hasSelected = profileSettings != nullptr;

    ui->inspectorContentWidget->setVisible(hasSelected);
    ui->inspectorEmptyWidget->setVisible(!hasSelected);
    if (!hasSelected)
    {
        inspectorFullProfileName.clear();
        inspectorFullServerText.clear();
        return;
    }

    const QString displayName = profileService->displayName(selectedProfileId);
    inspectorFullProfileName = displayName;
    ui->inspectorProfileNameLabel->setToolTip(displayName);

    const QString protocolSetting =
        profileSettings->value("VPN/Protocol", "atrust").toString();
    const QString protocolLabel =
        protocolSetting.compare("atrust", Qt::CaseInsensitive) == 0
            ? QStringLiteral("aTrust")
            : QStringLiteral("EasyConnect");
    ui->inspectorProtocolBadge->setText(protocolLabel);

    const ConnectionState state = connectionManager->state(selectedProfileId);
    const QString stateProp = connectionStateProperty(state);
    const std::optional<QString> proxyOwner = coordinator->systemProxyOwnerProfileId();
    const bool ownsSystemProxy =
        systemProxySession->isEnabled()
        && proxyOwner.has_value()
        && *proxyOwner == selectedProfileId;

    ui->inspectorStatusLabel->setText(inspectorStatusText(state, ownsSystemProxy));
    ui->inspectorStatusPill->setProperty("connectionState", stateProp);
    ui->inspectorStatusDot->setProperty("connectionState", stateProp);
    ui->inspectorStatusLabel->setProperty("connectionState", stateProp);
    repolishWidget(ui->inspectorStatusPill);
    repolishWidget(ui->inspectorStatusDot);
    repolishWidget(ui->inspectorStatusLabel);

    const QString serverAddress =
        profileSettings->value("VPN/ServerAddress").toString().trimmed();
    if (serverAddress.isEmpty())
    {
        inspectorFullServerText = QStringLiteral("未配置服务器");
        ui->inspectorServerLabel->setToolTip(QString());
    }
    else
    {
        inspectorFullServerText = QStringLiteral("服务器 · ") + serverAddress;
        ui->inspectorServerLabel->setToolTip(serverAddress);
    }

    ui->inspectorSystemProxyButton->setText(
        ownsSystemProxy ? QStringLiteral("清除系统代理") : QStringLiteral("设为系统代理")
    );

    const int socksPort = profileSettings->value("VPN/SOCKS5Port").toInt();
    if (socksPort > 0)
    {
        const QString endpoint = QStringLiteral("127.0.0.1:%1").arg(socksPort);
        ui->inspectorSocksChip->setEnabled(true);
        ui->inspectorSocksChip->setText(
            socksEndpointCopied
                ? QStringLiteral("SOCKS5 已复制")
                : QStringLiteral("SOCKS5 %1").arg(endpoint)
        );
        ui->inspectorSocksChip->setToolTip(QStringLiteral("点击复制 %1").arg(endpoint));
        ui->inspectorSocksChip->setProperty(
            "copied",
            socksEndpointCopied ? QStringLiteral("true") : QStringLiteral("false")
        );
    }
    else
    {
        ui->inspectorSocksChip->setEnabled(false);
        ui->inspectorSocksChip->setText(QStringLiteral("SOCKS5 未配置"));
        ui->inspectorSocksChip->setToolTip(QString());
        ui->inspectorSocksChip->setProperty("copied", QStringLiteral("false"));
    }
    repolishWidget(ui->inspectorSocksChip);

    const int httpPort = profileSettings->value("VPN/HTTPPort").toInt();
    if (httpPort > 0)
    {
        const QString endpoint = QStringLiteral("127.0.0.1:%1").arg(httpPort);
        ui->inspectorHttpChip->setEnabled(true);
        ui->inspectorHttpChip->setText(
            httpEndpointCopied
                ? QStringLiteral("HTTP 已复制")
                : QStringLiteral("HTTP %1").arg(endpoint)
        );
        ui->inspectorHttpChip->setToolTip(QStringLiteral("点击复制 %1").arg(endpoint));
        ui->inspectorHttpChip->setProperty(
            "copied",
            httpEndpointCopied ? QStringLiteral("true") : QStringLiteral("false")
        );
    }
    else
    {
        ui->inspectorHttpChip->setEnabled(false);
        ui->inspectorHttpChip->setText(QStringLiteral("HTTP 未配置"));
        ui->inspectorHttpChip->setToolTip(QString());
        ui->inspectorHttpChip->setProperty("copied", QStringLiteral("false"));
    }
    repolishWidget(ui->inspectorHttpChip);

    updateInspectorElidedTexts();
    QTimer::singleShot(0, this, &MainWindow::updateInspectorElidedTexts);
}

void MainWindow::updateInspectorElidedTexts()
{
    if (ui == nullptr
        || ui->inspectorContentWidget == nullptr
        || ui->inspectorProfileNameLabel == nullptr
        || ui->inspectorServerLabel == nullptr)
    {
        return;
    }

    const int contentWidth = ui->inspectorContentWidget->width();
    const int headerSpacing = ui->inspectorHeaderLayout != nullptr
        ? qMax(0, ui->inspectorHeaderLayout->spacing())
        : 6;
    const int headerUsedWidth =
        ui->inspectorProtocolBadge->sizeHint().width()
        + ui->inspectorStatusPill->sizeHint().width()
        + ui->inspectorSettingsButton->sizeHint().width()
        + ui->inspectorGuideButton->sizeHint().width()
        + ui->inspectorSystemProxyButton->sizeHint().width()
        + headerSpacing * 6;
    const int availableNameWidth = contentWidth > 0
        ? qMax(48, contentWidth - headerUsedWidth)
        : 240;
    const QFontMetrics nameMetrics(ui->inspectorProfileNameLabel->font());
    ui->inspectorProfileNameLabel->setText(
        nameMetrics.elidedText(inspectorFullProfileName, Qt::ElideRight, availableNameWidth)
    );

    const int detailSpacing = ui->inspectorDetailLayout != nullptr
        ? qMax(0, ui->inspectorDetailLayout->spacing())
        : 6;
    const int detailUsedWidth =
        ui->inspectorSocksChip->sizeHint().width()
        + ui->inspectorHttpChip->sizeHint().width()
        + detailSpacing * 3;
    const int availableServerWidth = contentWidth > 0
        ? qMax(48, contentWidth - detailUsedWidth)
        : 280;
    const QFontMetrics serverMetrics(ui->inspectorServerLabel->font());
    ui->inspectorServerLabel->setText(
        serverMetrics.elidedText(inspectorFullServerText, Qt::ElideRight, availableServerWidth)
    );
}

void MainWindow::copyInspectorEndpoint(bool isSocks)
{
    QSettings *profileSettings =
        !selectedProfileId.isEmpty() ? profileService->settingsFor(selectedProfileId) : nullptr;
    if (profileSettings == nullptr)
    {
        return;
    }

    const int port = profileSettings
        ->value(isSocks ? "VPN/SOCKS5Port" : "VPN/HTTPPort")
        .toInt();
    if (port <= 0)
    {
        return;
    }

    const QString endpoint = QStringLiteral("127.0.0.1:%1").arg(port);
    QApplication::clipboard()->setText(endpoint);

    if (isSocks)
    {
        socksEndpointCopied = true;
        const quint64 token = ++socksCopyToken;
        refreshInspector();
        QTimer::singleShot(1500, this, [this, token]()
        {
            if (socksCopyToken == token)
            {
                socksEndpointCopied = false;
                refreshInspector();
            }
        });
    }
    else
    {
        httpEndpointCopied = true;
        const quint64 token = ++httpCopyToken;
        refreshInspector();
        QTimer::singleShot(1500, this, [this, token]()
        {
            if (httpCopyToken == token)
            {
                httpEndpointCopied = false;
                refreshInspector();
            }
        });
    }
}

void MainWindow::refreshSelectionDependentActions()
{
    const bool hasSelected =
        !selectedProfileId.isEmpty()
        && profileService->settingsFor(selectedProfileId) != nullptr;
    const bool selectedActive = hasSelected && connectionManager->isActive(selectedProfileId);
    const bool selectedIsManaged =
        hasSelected
        && !profileService->usesOverrideConfiguration()
        && !selectedActive;

    ui->settingAction->setEnabled(true);
    ui->profileSettingAction->setEnabled(hasSelected);
    ui->configurationGuideAction->setEnabled(hasSelected && !selectedActive);
    ui->clearClientDataAction->setEnabled(hasSelected);
    ui->trustDeviceAction->setEnabled(hasSelected);
    ui->untrustDeviceAction->setEnabled(hasSelected);

    ui->inspectorSettingsButton->setEnabled(hasSelected);
    ui->inspectorGuideButton->setEnabled(hasSelected && !selectedActive);
    ui->inspectorSystemProxyButton->setEnabled(
        hasSelected && selectedActive && !systemProxySession->isBusy()
    );

    if (renameProfileAction != nullptr)
    {
        renameProfileAction->setEnabled(selectedIsManaged);
    }
    if (deleteProfileAction != nullptr)
    {
        deleteProfileAction->setEnabled(selectedIsManaged);
    }
    if (toggleSelectedProfileAction != nullptr)
    {
        toggleSelectedProfileAction->setEnabled(hasSelected);
        toggleSelectedProfileAction->setText(
            selectedActive ? QStringLiteral("断开当前配置") : QStringLiteral("连接当前配置")
        );
    }
    if (disconnectAllAction != nullptr)
    {
        disconnectAllAction->setEnabled(
            connectionManager != nullptr && connectionManager->hasAnyActiveSession()
        );
    }
}

void MainWindow::setupTrayIcon()
{
    trayMenu = new QMenu(this);
#ifdef Q_OS_MACOS
    trayIcon = nullptr;
    MacAppIntegration::setupStatusBarItem(
        trayMenu,
        [this]() { refreshTrayMenu(); },
        [this]() { showAndActivate(); }
    );
    MacAppIntegration::setStatusBarItemTooltip(QApplication::applicationName());
#else
    trayIcon = new QSystemTrayIcon(this);
    trayIcon->setIcon(QIcon(QStringLiteral(":/resource/icon.png")));
    trayIcon->setToolTip(QApplication::applicationName());
    connect(trayIcon, &QSystemTrayIcon::activated, this, [&](QSystemTrayIcon::ActivationReason reason)
    {
        switch (reason)
        {
        case QSystemTrayIcon::Context:
            break;
        default:
            showAndActivate();
            break;
        }
    });
    trayIcon->setContextMenu(trayMenu);
#endif
    refreshTrayMenu();
}

void MainWindow::refreshTrayMenu()
{
    if (trayMenu == nullptr)
    {
        return;
    }

    trayMenu->clear();

    const QStringList allIds = profileService->allProfileIds();
    if (allIds.isEmpty())
    {
        QAction *emptyAction = trayMenu->addAction(QStringLiteral("暂无 VPN 配置"));
        emptyAction->setEnabled(false);
    }
    for (const QString &profileId : allIds)
    {
        const ConnectionState state = connectionManager->state(profileId);
        const bool active = connectionManager->isActive(profileId);
        QSettings *profileSettings = profileService->settingsFor(profileId);
        const int socksPort = profileSettings != nullptr
            ? profileSettings->value("VPN/SOCKS5Port").toInt()
            : 0;

        const QString text = QStringLiteral("%1 %2 (:%3) — %4")
            .arg(
                trayStateMarker(state),
                profileService->displayName(profileId)
            )
            .arg(socksPort)
            .arg(active ? QStringLiteral("断开") : QStringLiteral("连接"));
        QAction *toggleAction = trayMenu->addAction(text);
        connect(toggleAction, &QAction::triggered, this, [this, profileId]()
        {
            connectionUiController->toggleProfile(profileId);
        });
    }

    trayMenu->addSeparator();
    trayDisconnectAllAction = trayMenu->addAction(QStringLiteral("全部断开"));
    trayDisconnectAllAction->setEnabled(connectionManager->hasAnyActiveSession());
    connect(trayDisconnectAllAction, &QAction::triggered, this, [this]()
    {
        connectionUiController->disconnectAll();
    });

    trayMenu->addSeparator();
    trayShowAction = trayMenu->addAction(QStringLiteral("打开主窗口"));
    connect(trayShowAction, &QAction::triggered, this, &MainWindow::showAndActivate);

    traySettingsAction = trayMenu->addAction(QStringLiteral("应用设置..."));
    connect(traySettingsAction, &QAction::triggered, this, &MainWindow::openAppSettings);

    trayCheckUpdateAction = trayMenu->addAction(QStringLiteral("检查更新"));
    connect(trayCheckUpdateAction, &QAction::triggered, this, [this]()
    {
        showAndActivate();
        triggerManualUpdateCheck();
    });

    trayMenu->addSeparator();
    trayCloseAction = trayMenu->addAction(
        QStringLiteral("退出 ") + QApplication::applicationName()
    );
    connect(trayCloseAction, &QAction::triggered, this, &MainWindow::gracefullyQuit);
}

void MainWindow::setupProfileMenu()
{
    profileSelectGroup = new QActionGroup(ui->profileMenu);
    profileSelectGroup->setExclusive(true);

    ui->profileMenu->addSeparator();
    toggleSelectedProfileAction = ui->profileMenu->addAction(QStringLiteral("连接当前配置"));
    disconnectAllAction = ui->profileMenu->addAction(QStringLiteral("全部断开"));
    ui->profileMenu->addSeparator();
    ui->profileMenu->addAction(ui->trustDeviceAction);
    ui->profileMenu->addAction(ui->untrustDeviceAction);
    ui->profileMenu->addAction(ui->clearClientDataAction);
    ui->profileMenu->addSeparator();
    newProfileAction = ui->profileMenu->addAction("新建配置");
    renameProfileAction = ui->profileMenu->addAction("重命名当前选中配置");
    deleteProfileAction = ui->profileMenu->addAction("删除当前选中配置");
    ui->profileMenu->addSeparator();

    connect(
        ui->configurationGuideAction,
        &QAction::triggered,
        this,
        [this]() { openConfigurationGuideForProfile(selectedProfileId); }
    );
    connect(toggleSelectedProfileAction, &QAction::triggered, this, [this]()
    {
        if (!selectedProfileId.isEmpty())
        {
            connectionUiController->toggleProfile(selectedProfileId);
        }
    });
    connect(disconnectAllAction, &QAction::triggered, this, [this]()
    {
        connectionUiController->disconnectAll();
    });
    connect(ui->clearLogAction, &QAction::triggered, this, [this]()
    {
        logEntries.clear();
        ui->logPlainTextEdit->clear();
    });
    connect(newProfileAction, &QAction::triggered, this, &MainWindow::createProfile);
    connect(renameProfileAction, &QAction::triggered, this,
            [this]() { renameProfile(selectedProfileId); });
    connect(deleteProfileAction, &QAction::triggered, this,
            [this]() { deleteProfile(selectedProfileId); });

    refreshProfileMenu();
}

void MainWindow::refreshProfileMenu()
{
    for (QAction *action : profileSelectActions)
    {
        if (profileSelectGroup != nullptr)
        {
            profileSelectGroup->removeAction(action);
        }
        ui->profileMenu->removeAction(action);
        delete action;
    }
    profileSelectActions.clear();

    const QStringList allIds = profileService->allProfileIds();
    if (allIds.isEmpty())
    {
        QAction *emptyAction = ui->profileMenu->addAction(QStringLiteral("暂无配置"));
        emptyAction->setEnabled(false);
        profileSelectActions.append(emptyAction);
    }
    for (const QString &profileId : allIds)
    {
        const ConnectionState state = connectionManager->state(profileId);
        const QString label = QStringLiteral("%1 %2")
            .arg(trayStateMarker(state), profileService->displayName(profileId));
        QAction *action = ui->profileMenu->addAction(label);
        action->setCheckable(true);
        action->setChecked(profileId == selectedProfileId);
        if (profileSelectGroup != nullptr)
        {
            profileSelectGroup->addAction(action);
        }
        connect(action, &QAction::triggered, this, [this, profileId]()
        {
            selectProfile(profileId);
        });
        profileSelectActions.append(action);
    }

    refreshSelectionDependentActions();
}

void MainWindow::setupWindowMenu()
{
    minimizeWindowAction = ui->windowMenu->addAction(QStringLiteral("最小化"));
    connect(minimizeWindowAction, &QAction::triggered, this, [this]()
    {
        QWidget *active = QApplication::activeWindow();
        QWidget *target = active != nullptr ? active : this;
        target->showMinimized();
    });

    ui->windowMenu->addSeparator();

#ifdef Q_OS_MACOS
    toggleTrayIconAction = ui->windowMenu->addAction(QStringLiteral("在菜单栏显示图标"));
#else
    toggleTrayIconAction = ui->windowMenu->addAction(QStringLiteral("在系统托盘显示图标"));
#endif
    toggleTrayIconAction->setCheckable(true);
    connect(toggleTrayIconAction, &QAction::toggled, this, [this](bool checked)
    {
        const ProfileManager profileManager;
        bool nextTray = checked;
#ifdef Q_OS_MACOS
        if (!nextTray && !profileManager.showDockIconEnabled())
        {
            profileManager.setShowDockIconEnabled(true);
        }
#endif
        profileManager.setShowTrayIconEnabled(nextTray);
        applyAppearancePreferences(true);
    });

#ifdef Q_OS_MACOS
    toggleDockIconAction = ui->windowMenu->addAction(QStringLiteral("在 Dock 栏显示图标"));
    toggleDockIconAction->setCheckable(true);
    connect(toggleDockIconAction, &QAction::toggled, this, [this](bool checked)
    {
        const ProfileManager profileManager;
        if (!checked && !profileManager.showTrayIconEnabled())
        {
            profileManager.setShowTrayIconEnabled(true);
        }
        profileManager.setShowDockIconEnabled(checked);
        applyAppearancePreferences(true);
    });
#endif
}

void MainWindow::setupShortcutsAndMenus()
{
    assignMenuShortcut(ui->closeWindowAction, QKeySequence::Close, QKeySequence(Qt::CTRL | Qt::Key_W));
    connect(ui->closeWindowAction, &QAction::triggered, this, &MainWindow::closeActiveWindow);

    assignMenuShortcut(
        ui->settingAction,
        QKeySequence::Preferences,
        QKeySequence(Qt::CTRL | Qt::Key_Comma)
    );
    assignMenuShortcut(ui->exitAction, QKeySequence::Quit, QKeySequence(Qt::CTRL | Qt::Key_Q));
    ui->exitAction->setShortcutContext(Qt::ApplicationShortcut);
    assignMenuShortcut(ui->openLogAction, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L));
    assignMenuShortcut(ui->checkUpdateAction, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_U));
    assignMenuShortcut(newProfileAction, QKeySequence::New, QKeySequence(Qt::CTRL | Qt::Key_N));
    assignMenuShortcut(toggleSelectedProfileAction, QKeySequence(Qt::CTRL | Qt::Key_Return));
    assignMenuShortcut(disconnectAllAction, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D));
    assignMenuShortcut(ui->clearLogAction, QKeySequence(Qt::CTRL | Qt::Key_K));
    assignMenuShortcut(minimizeWindowAction, QKeySequence(Qt::CTRL | Qt::Key_M));
}

void MainWindow::applyAppearancePreferences(bool preserveWindowFocus)
{
    const ProfileManager profileManager;
    bool showTrayIcon = profileManager.showTrayIconEnabled();
    bool showDockIcon = true;

#ifdef Q_OS_MACOS
    showDockIcon = profileManager.showDockIconEnabled();
    if (!showTrayIcon && !showDockIcon)
    {
        showTrayIcon = true;
        profileManager.setShowTrayIconEnabled(true);
    }
#endif

#ifdef Q_OS_MACOS
    MacAppIntegration::setStatusBarItemVisible(showTrayIcon);
    const bool hasVisibleSetting =
        (settingWindow != nullptr && settingWindow->isVisible())
        || (appSettingsWindow != nullptr && appSettingsWindow->isVisible());
    const bool keepForeground = preserveWindowFocus && (isVisible() || hasVisibleSetting);
    MacAppIntegration::setDockIconVisible(showDockIcon, keepForeground);
    if (keepForeground)
    {
        QTimer::singleShot(0, this, [this]()
        {
            if (appSettingsWindow != nullptr && appSettingsWindow->isVisible())
            {
                appSettingsWindow->raise();
                appSettingsWindow->activateWindow();
                MacAppIntegration::activateApplication();
                return;
            }
            if (settingWindow != nullptr && settingWindow->isVisible())
            {
                settingWindow->raise();
                settingWindow->activateWindow();
                MacAppIntegration::activateApplication();
                return;
            }
            if (isVisible())
            {
                raise();
                activateWindow();
                MacAppIntegration::activateApplication();
            }
        });
    }
#else
    if (trayIcon != nullptr)
    {
        trayIcon->setVisible(showTrayIcon);
    }
    Q_UNUSED(preserveWindowFocus);
    Q_UNUSED(showDockIcon);
#endif

    QApplication::setQuitOnLastWindowClosed(!shouldKeepRunningInBackground());

    if (toggleTrayIconAction != nullptr)
    {
        const QSignalBlocker blocker(toggleTrayIconAction);
        toggleTrayIconAction->setChecked(showTrayIcon);
    }
    if (toggleDockIconAction != nullptr)
    {
        const QSignalBlocker blocker(toggleDockIconAction);
        toggleDockIconAction->setChecked(showDockIcon);
    }
}

bool MainWindow::isTrayIconVisible() const
{
#ifdef Q_OS_MACOS
    return MacAppIntegration::isStatusBarItemVisible();
#else
    return trayIcon != nullptr && trayIcon->isVisible();
#endif
}

bool MainWindow::shouldKeepRunningInBackground() const
{
#ifdef Q_OS_MACOS
    return true;
#else
    return ProfileManager().showTrayIconEnabled();
#endif
}

void MainWindow::closeActiveWindow()
{
    if (QWidget *active = QApplication::activeWindow())
    {
        active->close();
        return;
    }
    close();
}

void MainWindow::triggerManualUpdateCheck()
{
    if (updateChecker == nullptr || manualUpdateCheckPending)
    {
        return;
    }
    manualUpdateCheckPending = true;
    ui->checkUpdatePushButton->setEnabled(false);
    ui->checkUpdatePushButton->setText(QStringLiteral("检查中..."));
    updateChecker->check();
}

void MainWindow::finishManualUpdateCheckUi()
{
    ui->checkUpdatePushButton->setEnabled(true);
    ui->checkUpdatePushButton->setText(QStringLiteral("检查更新"));
}

void MainWindow::showAndActivate()
{
    if (quittingInProgress)
    {
        return;
    }
    if (isMinimized())
    {
        setWindowState(windowState() & ~Qt::WindowMinimized);
    }
    show();
    raise();
    activateWindow();
#ifdef Q_OS_MACOS
    MacAppIntegration::activateApplication();
#endif
}

void MainWindow::handleApplicationReopen()
{
    if (quittingInProgress)
    {
        return;
    }
    if (isVisible() && !isMinimized())
    {
        raise();
        activateWindow();
        if (appSettingsWindow != nullptr && appSettingsWindow->isVisible())
        {
            appSettingsWindow->raise();
            appSettingsWindow->activateWindow();
        }
        if (settingWindow != nullptr && settingWindow->isVisible())
        {
            settingWindow->raise();
            settingWindow->activateWindow();
        }
#ifdef Q_OS_MACOS
        MacAppIntegration::activateApplication();
#endif
        return;
    }
    showAndActivate();
}

void MainWindow::selectProfile(const QString &profileId)
{
    const bool needsBackendSwitch =
        !profileService->usesOverrideConfiguration()
        && !profileId.isEmpty()
        && profileService->currentProfileId() != profileId
        && profileService->allProfileIds().contains(profileId);
    if (selectedProfileId == profileId && !needsBackendSwitch)
    {
        return;
    }

    if (needsBackendSwitch)
    {
        profileService->switchTo(profileId);
    }

    selectedProfileId = profileId;
    socksEndpointCopied = false;
    httpEndpointCopied = false;
    ++socksCopyToken;
    ++httpCopyToken;

    refreshAllProfileCards();
    refreshProfileMenu();
    refreshInspector();
}

void MainWindow::createProfile()
{
    bool ok = false;
    const QString name = QInputDialog::getText(
        this,
        "新建配置",
        "请输入配置名称：\n（仅支持字母、数字、下划线和连字符）",
        QLineEdit::Normal,
        "",
        &ok
    );
    if (!ok)
    {
        return;
    }

    const QString newProfileId =
        profileService->createProfileFrom(name, selectedProfileId);
    if (newProfileId.isEmpty())
    {
        QMessageBox::critical(this, "创建失败", "无法创建新配置。");
        return;
    }

    upgradeSettingsForProfile(newProfileId);

    QSettings *newSettings = profileService->settingsFor(newProfileId);
    const int socksPort = newSettings ? newSettings->value("VPN/SOCKS5Port").toInt() : 0;
    const int httpPort = newSettings ? newSettings->value("VPN/HTTPPort").toInt() : 0;

    selectProfile(newProfileId);
    qInfo().noquote()
        << QStringLiteral("已创建配置「%1」（自动分配 SOCKS5 端口 %2，HTTP 端口 %3）")
               .arg(newProfileId)
               .arg(socksPort)
               .arg(httpPort);

    promptConfigurationGuide(
        newProfileId,
        "配置已创建",
        QStringLiteral(
            "配置 \"%1\" 已创建（SOCKS5 :%2，HTTP :%3）。\n是否现在使用配置引导完成服务器与账号设置？"
        ).arg(newProfileId).arg(socksPort).arg(httpPort)
    );
}

void MainWindow::openAppSettings()
{
    if (appSettingsWindow != nullptr)
    {
        if (appSettingsWindow->isMinimized())
        {
            appSettingsWindow->setWindowState(appSettingsWindow->windowState() & ~Qt::WindowMinimized);
        }
        appSettingsWindow->refreshProfilesList();
        appSettingsWindow->show();
        appSettingsWindow->raise();
        appSettingsWindow->activateWindow();
#ifdef Q_OS_MACOS
        MacAppIntegration::activateApplication();
#endif
        return;
    }

    appSettingsWindow = new AppSettingsWindow(profileService, this);
    connect(appSettingsWindow, &AppSettingsWindow::settingsApplied, this,
            [this]() { applyAppearancePreferences(true); });
    connect(appSettingsWindow, &AppSettingsWindow::clearSystemProxyRequested, this,
            [this]() { ui->disableProxyAction->trigger(); });
    connect(appSettingsWindow, &AppSettingsWindow::profilesImported, this,
            [this](const QStringList &importedIds)
            {
                if (!importedIds.isEmpty()
                    && (selectedProfileId.isEmpty()
                        || profileService->settingsFor(selectedProfileId) == nullptr))
                {
                    selectedProfileId = importedIds.first();
                }
                rebuildProfileCards();
                refreshLogFilterCombo();
                refreshProfileMenu();
                refreshTrayMenu();
            });
    appSettingsWindow->show();
    appSettingsWindow->raise();
    appSettingsWindow->activateWindow();
#ifdef Q_OS_MACOS
    MacAppIntegration::activateApplication();
#endif
}

void MainWindow::openSettingsForProfile(const QString &profileId)
{
    QSettings *profileSettings = nullptr;
    QString effectiveProfileId;
    QString displayName;
    bool sessionActive = false;

    if (!profileId.isEmpty())
    {
        profileSettings = profileService->settingsFor(profileId);
        if (profileSettings == nullptr)
        {
            QMessageBox::warning(this, "设置", "无法加载该配置文件。");
            return;
        }
        selectProfile(profileId);
        effectiveProfileId = profileId;
        displayName = profileService->displayName(profileId);
        sessionActive = connectionManager->isActive(profileId);
    }

    if (settingWindow != nullptr)
    {
        if (settingWindow->targetProfileId() == effectiveProfileId)
        {
            if (settingWindow->isMinimized())
            {
                settingWindow->setWindowState(settingWindow->windowState() & ~Qt::WindowMinimized);
            }
            settingWindow->show();
            settingWindow->raise();
            settingWindow->activateWindow();
#ifdef Q_OS_MACOS
            MacAppIntegration::activateApplication();
#endif
            return;
        }
        settingWindow->close();
    }

    settingWindow = new SettingWindow(
        this,
        profileSettings,
        effectiveProfileId,
        displayName,
        sessionActive
    );
    connect(settingWindow, &SettingWindow::settingsApplied, this,
            [this](const QString &updatedId)
            {
                if (!updatedId.isEmpty())
                {
                    if (updatedId == selectedProfileId)
                    {
                        socksEndpointCopied = false;
                        httpEndpointCopied = false;
                        ++socksCopyToken;
                        ++httpCopyToken;
                    }
                    refreshProfileCard(updatedId);
                    refreshTrayMenu();
                    refreshInspector();
                }
                applyAppearancePreferences(true);
            });
    settingWindow->show();
    settingWindow->raise();
    settingWindow->activateWindow();
#ifdef Q_OS_MACOS
    MacAppIntegration::activateApplication();
#endif
}

void MainWindow::openConfigurationGuideForProfile(const QString &profileId)
{
    if (profileId.isEmpty())
    {
        QMessageBox::information(this, "配置引导", "请先新建一个 VPN 配置。");
        return;
    }

    const QString displayName = profileService->displayName(profileId);
    if (connectionManager->isActive(profileId))
    {
        QMessageBox::warning(
            this,
            "无法修改配置",
            QStringLiteral("请先断开配置「%1」的 VPN 连接，再使用配置引导。").arg(displayName)
        );
        return;
    }

    QSettings *profileSettings = profileService->settingsFor(profileId);
    if (profileSettings == nullptr)
    {
        QMessageBox::warning(this, "配置引导", "无法加载该配置文件。");
        return;
    }

    if (settingWindow != nullptr && settingWindow->targetProfileId() == profileId)
    {
        settingWindow->close();
    }

    const QString oldServerAddress =
        profileSettings->value("VPN/ServerAddress").toString();
    const int oldServerPort =
        profileSettings->value("VPN/ServerPort").toInt();
    const QString oldProtocol =
        profileSettings->value("VPN/Protocol").toString();
    const QString oldAuthType =
        profileSettings->value("VPN/AuthType").toString();
    const QString oldEasyConnectAuthType =
        profileSettings->value("VPN/EasyConnectAuthType").toString();
    const QString oldLoginDomain =
        profileSettings->value("VPN/LoginDomain").toString();
    const QString oldLoginUrl =
        profileSettings->value("VPN/LoginURL").toString();

    ConfigurationGuideDialog guide(this, profileSettings);
    guide.setWindowTitle(QStringLiteral("配置引导 - ") + displayName);
    if (guide.exec() != QDialog::Accepted)
    {
        return;
    }
    guide.applyTo(*profileSettings);

    const bool authenticationSettingsChanged =
        oldServerAddress != profileSettings->value("VPN/ServerAddress").toString()
        || oldServerPort != profileSettings->value("VPN/ServerPort").toInt()
        || oldProtocol != profileSettings->value("VPN/Protocol").toString()
        || oldAuthType != profileSettings->value("VPN/AuthType").toString()
        || oldEasyConnectAuthType
            != profileSettings->value("VPN/EasyConnectAuthType").toString()
        || oldLoginDomain != profileSettings->value("VPN/LoginDomain").toString()
        || oldLoginUrl != profileSettings->value("VPN/LoginURL").toString();
    if (authenticationSettingsChanged)
    {
        ApplicationPaths::clearClientData(profileId);
    }

    refreshProfileCard(profileId);
    refreshTrayMenu();
    refreshInspector();
    qInfo().noquote() << QStringLiteral("已通过配置引导更新配置「%1」").arg(displayName);
}

void MainWindow::promptFirstLaunchGuide()
{
    promptConfigurationGuide(
        selectedProfileId,
        "欢迎使用 xTrust",
        "检测到这是首次启动，是否现在配置 VPN 服务器？"
    );
}

void MainWindow::promptConfigurationGuide(
    const QString &profileId,
    const QString &windowTitle,
    const QString &text
)
{
    QMessageBox messageBox(this);
    messageBox.setWindowTitle(windowTitle);
    messageBox.setText(text);
    messageBox.setInformativeText(
        "配置引导将协助你选择协议、填写服务器地址、认证方式和登录凭据。"
    );

    QPushButton *startButton = messageBox.addButton(
        "使用配置引导",
        QMessageBox::AcceptRole
    );
    messageBox.addButton("稍后配置", QMessageBox::RejectRole);
    messageBox.setDefaultButton(startButton);
    messageBox.exec();

    if (messageBox.clickedButton() == startButton)
    {
        openConfigurationGuideForProfile(profileId);
    }
}

void MainWindow::renameProfile(const QString &profileId)
{
    if (profileId.isEmpty()
        || (profileService->usesOverrideConfiguration()
            && profileId == profileService->currentProfileId()))
    {
        QMessageBox::warning(this, "重命名失败", "自定义参数配置不可重命名，或当前未选中有效配置。");
        return;
    }

    if (connectionManager->isActive(profileId))
    {
        QMessageBox::warning(
            this,
            "重命名失败",
            QStringLiteral("请先断开配置「%1」的 VPN 连接，再重命名。").arg(profileId)
        );
        return;
    }

    bool ok = false;
    const QString name = QInputDialog::getText(
        this,
        "重命名配置",
        "请输入新配置名称：\n（仅支持字母、数字、下划线和连字符）",
        QLineEdit::Normal,
        profileId,
        &ok
    );
    if (!ok)
    {
        return;
    }

    const QString normalizedName = profileService->normalizeProfileId(name);
    if (normalizedName.isEmpty())
    {
        QMessageBox::warning(this, "重命名失败", "配置名称不能为空。");
        return;
    }
    if (normalizedName == profileId)
    {
        return;
    }

    if (settingWindow != nullptr && settingWindow->targetProfileId() == profileId)
    {
        settingWindow->close();
    }

    if (!connectionManager->renameInactiveSession(profileId, normalizedName)
        || !profileService->renameProfile(profileId, normalizedName))
    {
        QMessageBox::warning(this, "重命名失败", "目标配置已存在，或当前配置不可重命名。");
        return;
    }

    if (selectedProfileId == profileId)
    {
        selectedProfileId = normalizedName;
    }
    rebuildProfileCards();
    refreshLogFilterCombo();
    refreshProfileMenu();
    refreshTrayMenu();
    qInfo().noquote() << QStringLiteral("配置「%1」已重命名为「%2」").arg(profileId, normalizedName);
}

void MainWindow::deleteProfile(const QString &profileId)
{
    if (profileId.isEmpty()
        || (profileService->usesOverrideConfiguration()
            && profileId == profileService->currentProfileId()))
    {
        QMessageBox::warning(this, "删除失败", "自定义参数配置不可删除，或当前未选中有效配置。");
        return;
    }

    if (connectionManager->isActive(profileId))
    {
        QMessageBox::warning(
            this,
            "删除失败",
            QStringLiteral("请先断开配置「%1」的 VPN 连接，再删除。").arg(profileId)
        );
        return;
    }

    QMessageBox messageBox(this);
    messageBox.setWindowTitle("删除配置");
    messageBox.setText("确认删除配置 \"" + profileId + "\" 吗？");
    messageBox.addButton(QMessageBox::Yes)->setText("是");
    messageBox.addButton(QMessageBox::No)->setText("否");
    messageBox.setDefaultButton(QMessageBox::No);
    if (messageBox.exec() != QMessageBox::Yes)
    {
        return;
    }

    if (settingWindow != nullptr && settingWindow->targetProfileId() == profileId)
    {
        settingWindow->close();
    }

    connectionManager->removeInactiveSession(profileId);
    if (!profileService->removeProfile(profileId))
    {
        QMessageBox::warning(this, "删除失败", "无法删除该配置文件。");
        return;
    }

    if (selectedProfileId == profileId)
    {
        selectedProfileId = profileService->currentProfileId();
    }
    rebuildProfileCards();
    refreshLogFilterCombo();
    refreshProfileMenu();
    refreshTrayMenu();
    qInfo().noquote() << "已删除配置：" + profileId;
}

void MainWindow::setDeviceTrust(const QString &profileId, bool trusted)
{
    if (profileId.isEmpty())
    {
        return;
    }

    QSettings *profileSettings = profileService->settingsFor(profileId);
    if (profileSettings == nullptr)
    {
        return;
    }
    const QString displayName = profileService->displayName(profileId);
    const QString actionName = trusted ? QStringLiteral("设置授信设备") : QStringLiteral("取消授信设备");

    try
    {
        DeviceTrust::set(
            this,
            profileSettings->value("VPN/Protocol", "atrust").toString(),
            profileSettings->value("VPN/ServerAddress").toString(),
            profileSettings->value("VPN/ServerPort").toInt(),
            profileId,
            trusted
        );
        qInfo().noquote() << QStringLiteral("[%1] %2成功").arg(displayName, actionName);
        QMessageBox::information(
            this,
            "成功",
            QStringLiteral("配置「%1」已%2").arg(displayName, actionName)
        );
    }
    catch (const std::runtime_error &e)
    {
        qWarning().noquote()
            << QStringLiteral("[%1] %2失败：%3").arg(displayName, actionName, QString(e.what()));
        QMessageBox::critical(
            this,
            "错误",
            QStringLiteral("配置「%1」%2失败：\n%3").arg(displayName, actionName, QString(e.what()))
        );
    }
}

void MainWindow::clearClientDataForProfile(const QString &profileId)
{
    if (profileId.isEmpty())
    {
        return;
    }

    const QString displayName = profileService->displayName(profileId);
    QMessageBox messageBox(this);
    messageBox.setWindowTitle("清理登录缓存");
    messageBox.setText(QStringLiteral("是否清理配置「%1」的登录缓存？").arg(displayName));

    messageBox.addButton(QMessageBox::Yes)->setText("是");
    messageBox.addButton(QMessageBox::No)->setText("否");
    messageBox.setDefaultButton(QMessageBox::Yes);

    if (messageBox.exec() == QMessageBox::No)
    {
        return;
    }

    ApplicationPaths::clearClientData(profileId);
    qInfo().noquote() << QStringLiteral("已清理配置「%1」的登录缓存").arg(displayName);
}

void MainWindow::upgradeAllProfileSettings()
{
    for (const QString &profileId : profileService->allProfileIds())
    {
        upgradeSettingsForProfile(profileId);
    }
}

void MainWindow::upgradeSettingsForProfile(const QString &profileId)
{
    QSettings *profileSettings = profileService->settingsFor(profileId);
    if (profileSettings == nullptr)
    {
        return;
    }

    const SettingsMigrationAction action = SettingsMigrator::prepare(*profileSettings);
    if (action == SettingsMigrationAction::MigrateAutoStart)
    {
        profileService->migrateAutoStartSetting(
            profileSettings->value("Common/AutoStart", false).toBool()
        );
    }
    else if (action == SettingsMigrationAction::RecommendReset)
    {
        QMessageBox msgBox(this);
        msgBox.setText("存在配置更新");
        msgBox.setInformativeText(
            QStringLiteral("配置「%1」建议恢复默认设置，以使用优化的配置。\n\n是否恢复默认设置？")
                .arg(profileService->displayName(profileId))
        );
        msgBox.setStandardButtons(QMessageBox::Ok | QMessageBox::Cancel);
        msgBox.setDefaultButton(QMessageBox::Cancel);

        const bool reset = msgBox.exec() == QMessageBox::Ok;
        SettingsMigrator::finish(*profileSettings, reset);
        if (reset)
        {
            QMessageBox::information(this, "完成", "已恢复默认设置。");
        }
        return;
    }
    SettingsMigrator::finish(*profileSettings, false);
}

void MainWindow::updateVersionInfo()
{
    const VersionInfo &versionInfo = updateChecker->versionInfo();
    ui->versionLabel->setText("版本 " + versionInfo.uiVersion);
    ui->versionLabel->setToolTip(
        "UI 版本：" + versionInfo.uiVersion + "（最新：" + versionInfo.uiLatest + "）\n"
        "核心版本：" + versionInfo.coreVersion + "（最新：" + versionInfo.coreLatest + "）"
    );
}

void MainWindow::showNotification(
    const QString &title,
    const QString &content,
    QSystemTrayIcon::MessageIcon icon
)
{
#ifdef Q_OS_MACOS
    Q_UNUSED(icon);
    if (!isTrayIconVisible())
    {
        return;
    }
    MacAppIntegration::showNotification(title, content);
#else
    if (trayIcon == nullptr || !trayIcon->isVisible())
    {
        return;
    }
    disconnect(trayIcon, &QSystemTrayIcon::messageClicked, nullptr, nullptr);
    trayIcon->showMessage(
        title,
        content,
        icon,
        10000
    );

    connect(trayIcon, &QSystemTrayIcon::messageClicked, this, [this]()
    {
        disconnect(trayIcon, &QSystemTrayIcon::messageClicked, nullptr, nullptr);
        showAndActivate();
    });
#endif
}

void MainWindow::cleanUpWhenQuit()
{
    for (const QString &profileId : profileService->allProfileIds())
    {
        QSettings *profileSettings = profileService->settingsFor(profileId);
        if (profileSettings == nullptr)
        {
            continue;
        }
        if (profileSettings->value("Common/ConfigVersion", 0).toInt() <=
            ApplicationConstants::ConfigVersion)
        {
            profileSettings->setValue(
                "Common/ConfigVersion",
                ApplicationConstants::ConfigVersion
            );
        }
        profileSettings->sync();
    }

    coordinator->prepareForShutdown();
}

void MainWindow::gracefullyQuit()
{
    quittingInProgress = true;
    if (connectionManager != nullptr && connectionManager->hasAnyActiveSession())
    {
        connectionUiController->disconnectAll();
        QTimer::singleShot(5000, qApp, &QCoreApplication::quit);
    }
    else
    {
        qApp->quit();
    }
}

MainWindow::~MainWindow()
{
#ifdef Q_OS_MACOS
    MacAppIntegration::removeUnifiedTitleBar(this);
    MacAppIntegration::destroyStatusBarItem();
    MacAppIntegration::installReopenHandler({});
#endif
    delete coordinator;
    coordinator = nullptr;

    QObject::disconnect(applicationLogger, nullptr, this, nullptr);
    delete ui;
    ui = nullptr;
}
