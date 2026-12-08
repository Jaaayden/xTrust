#include "presentation/dialogs/appsettingswindow/appsettingswindow.h"

#include <QAbstractButton>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStyleHints>
#include <QUrl>
#include <QVBoxLayout>

#include "application/profilebackup.h"
#include "application/profileservice.h"
#include "infrastructure/platform/autostart.h"
#include "infrastructure/settings/profilemanager.h"
#include "infrastructure/storage/applicationpaths.h"
#include "presentation/widgets/toggleswitch.h"

namespace
{
bool appendStyleSheet(const QString &path, QString &styleSheet)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return false;
    }
    styleSheet.append(QString::fromUtf8(file.readAll()));
    styleSheet.append('\n');
    return true;
}

QFrame *makeDivider(const char *role, QWidget *parent)
{
    auto *line = new QFrame(parent);
    line->setFrameShape(QFrame::NoFrame);
    line->setFixedHeight(1);
    line->setProperty("role", QString::fromLatin1(role));
    return line;
}

QFrame *addCardSection(
    QVBoxLayout *pageLayout,
    const QString &title,
    QVBoxLayout *&outCardLayout,
    QWidget *parent
)
{
    auto *wrapper = new QWidget(parent);
    auto *wrapperLayout = new QVBoxLayout(wrapper);
    wrapperLayout->setContentsMargins(0, 0, 0, 0);
    wrapperLayout->setSpacing(8);

    auto *titleLabel = new QLabel(title, wrapper);
    titleLabel->setProperty("role", QStringLiteral("sectionTitle"));
    wrapperLayout->addWidget(titleLabel);

    auto *card = new QFrame(wrapper);
    card->setProperty("role", QStringLiteral("settingsCard"));
    outCardLayout = new QVBoxLayout(card);
    outCardLayout->setContentsMargins(0, 0, 0, 0);
    outCardLayout->setSpacing(0);
    wrapperLayout->addWidget(card);

    pageLayout->addWidget(wrapper);
    return card;
}

QWidget *addCardRow(
    QVBoxLayout *cardLayout,
    const QString &title,
    const QString &subtitle,
    QWidget *controlWidget,
    bool withTopDivider = true
)
{
    QWidget *card = cardLayout->parentWidget();
    if (withTopDivider)
    {
        auto *dividerWrap = new QWidget(card);
        auto *dividerLayout = new QHBoxLayout(dividerWrap);
        dividerLayout->setContentsMargins(16, 0, 16, 0);
        dividerLayout->addWidget(makeDivider("rowDivider", dividerWrap));
        cardLayout->addWidget(dividerWrap);
    }

    auto *rowWidget = new QWidget(card);
    auto *rowLayout = new QHBoxLayout(rowWidget);
    rowLayout->setContentsMargins(16, 11, 16, 11);
    rowLayout->setSpacing(16);

    auto *textLayout = new QVBoxLayout;
    textLayout->setContentsMargins(0, 0, 0, 0);
    textLayout->setSpacing(2);

    auto *titleLabel = new QLabel(title, rowWidget);
    titleLabel->setProperty("role", QStringLiteral("rowTitle"));
    textLayout->addWidget(titleLabel);

    if (!subtitle.isEmpty())
    {
        auto *subtitleLabel = new QLabel(subtitle, rowWidget);
        subtitleLabel->setProperty("role", QStringLiteral("rowSubtitle"));
        subtitleLabel->setWordWrap(true);
        textLayout->addWidget(subtitleLabel);
    }

    rowLayout->addLayout(textLayout, 1);

    if (controlWidget != nullptr)
    {
        controlWidget->setParent(rowWidget);
        rowLayout->addWidget(controlWidget, 0, Qt::AlignVCenter | Qt::AlignRight);
    }

    cardLayout->addWidget(rowWidget);
    return rowWidget;
}

QPushButton *makeSecondaryButton(const QString &text, QWidget *parent = nullptr)
{
    auto *button = new QPushButton(text, parent);
    button->setProperty("role", QStringLiteral("secondaryButton"));
    button->setCursor(Qt::PointingHandCursor);
    return button;
}
} // namespace

AppSettingsWindow::AppSettingsWindow(
    ProfileService *profileService,
    QWidget *parent
)
    : QDialog(parent, Qt::Window),
      profileService(profileService)
{
    setObjectName(QStringLiteral("AppSettingsWindow"));
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(QStringLiteral("应用设置"));
    resize(640, 720);
    setMinimumSize(580, 560);

    buildUi();

    QStyleHints *styleHints = QGuiApplication::styleHints();
    applyColorScheme(styleHints->colorScheme());
    connect(styleHints, &QStyleHints::colorSchemeChanged,
            this, &AppSettingsWindow::applyColorScheme);

    loadSettings();
    refreshProfilesList();

#ifdef Q_OS_MACOS
    connect(showDockIconSwitch, &QAbstractButton::toggled, this, [this](bool checked)
    {
        if (!checked && !showTrayIconSwitch->isChecked())
        {
            showTrayIconSwitch->setChecked(true);
        }
    });
    connect(showTrayIconSwitch, &QAbstractButton::toggled, this, [this](bool checked)
    {
        if (!checked && !showDockIconSwitch->isChecked())
        {
            showDockIconSwitch->setChecked(true);
        }
    });
#endif

    auto *applyShortcut = new QShortcut(QKeySequence::Save, this);
    connect(applyShortcut, &QShortcut::activated, this, [this]()
    {
        if (applyButton != nullptr && applyButton->isEnabled())
        {
            applyButton->click();
        }
    });

    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(applyButton, &QPushButton::clicked, this, [this]()
    {
        applySettings();
        loadSettings();
        emit settingsApplied();
    });
    connect(okButton, &QPushButton::clicked, this, [this]()
    {
        applySettings();
        emit settingsApplied();
        accept();
    });
}

AppSettingsWindow::~AppSettingsWindow() = default;

void AppSettingsWindow::buildUi()
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    auto *headerWidget = new QWidget(this);
    headerWidget->setObjectName(QStringLiteral("settingsHeaderWidget"));
    auto *headerLayout = new QVBoxLayout(headerWidget);
    headerLayout->setContentsMargins(24, 16, 24, 14);
    headerLayout->setSpacing(4);

    auto *titleLabel = new QLabel(QStringLiteral("应用设置"), headerWidget);
    titleLabel->setObjectName(QStringLiteral("settingsTitleLabel"));
    headerLayout->addWidget(titleLabel);

    auto *subtitleLabel = new QLabel(
        QStringLiteral("管理 xTrust 全局启动项、外观托盘、系统代理及多配置备份恢复"),
        headerWidget
    );
    subtitleLabel->setObjectName(QStringLiteral("settingsSubtitleLabel"));
    headerLayout->addWidget(subtitleLabel);

    rootLayout->addWidget(headerWidget);

    auto *headerDivider = makeDivider("headerDivider", this);
    headerDivider->setObjectName(QStringLiteral("headerDivider"));
    rootLayout->addWidget(headerDivider);

    auto *scrollArea = new QScrollArea(this);
    scrollArea->setObjectName(QStringLiteral("settingsScrollArea"));
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    if (scrollArea->viewport() != nullptr)
    {
        scrollArea->viewport()->setObjectName(QStringLiteral("settingsScrollAreaViewport"));
    }

    auto *content = new QWidget(scrollArea);
    content->setProperty("role", QStringLiteral("settingsPage"));
    auto *pageLayout = new QVBoxLayout(content);
    pageLayout->setContentsMargins(24, 16, 24, 24);
    pageLayout->setSpacing(18);
    scrollArea->setWidget(content);

    // 1. 启动与更新
    QVBoxLayout *startupLayout = nullptr;
    addCardSection(pageLayout, QStringLiteral("启动与更新"), startupLayout, content);

    autoStartSwitch = new ToggleSwitch;
    autoStartSwitch->setObjectName(QStringLiteral("autoStartSwitch"));
    addCardRow(
        startupLayout,
        QStringLiteral("开机自启动"),
        QStringLiteral("登录系统时自动启动 xTrust"),
        autoStartSwitch,
        false
    );

    silentStartSwitch = new ToggleSwitch;
    silentStartSwitch->setObjectName(QStringLiteral("silentStartSwitch"));
    addCardRow(
        startupLayout,
        QStringLiteral("静默启动"),
        QStringLiteral("启动后不弹出主窗口，直接驻留后台"),
        silentStartSwitch
    );

    checkUpdateAfterStartSwitch = new ToggleSwitch;
    checkUpdateAfterStartSwitch->setObjectName(QStringLiteral("checkUpdateAfterStartSwitch"));
    addCardRow(
        startupLayout,
        QStringLiteral("启动时自动检查更新"),
        QStringLiteral("打开 xTrust 时在后台检查 GitHub Releases 新版本"),
        checkUpdateAfterStartSwitch
    );

    // 2. 外观与后台
    QVBoxLayout *appearanceLayout = nullptr;
    addCardSection(pageLayout, QStringLiteral("外观与后台"), appearanceLayout, content);

    showTrayIconSwitch = new ToggleSwitch;
    showTrayIconSwitch->setObjectName(QStringLiteral("showTrayIconSwitch"));
#ifdef Q_OS_MACOS
    addCardRow(
        appearanceLayout,
        QStringLiteral("在菜单栏显示图标"),
        QStringLiteral("在顶部菜单栏快速切换 VPN、查看状态与唤出主窗口"),
        showTrayIconSwitch,
        false
    );

    showDockIconSwitch = new ToggleSwitch;
    showDockIconSwitch->setObjectName(QStringLiteral("showDockIconSwitch"));
    addCardRow(
        appearanceLayout,
        QStringLiteral("在 Dock 栏显示图标"),
        QStringLiteral("关闭后仅保留菜单栏图标，关闭窗口时软件在后台持续运行"),
        showDockIconSwitch
    );
#else
    addCardRow(
        appearanceLayout,
        QStringLiteral("在系统托盘显示图标"),
        QStringLiteral("关闭窗口时最小化到系统托盘继续保持 VPN 运行"),
        showTrayIconSwitch,
        false
    );
#endif

    // 3. 系统代理与诊断
    QVBoxLayout *systemLayout = nullptr;
    addCardSection(pageLayout, QStringLiteral("系统代理与诊断"), systemLayout, content);

    suppressProxyOverrideWarningSwitch = new ToggleSwitch;
    suppressProxyOverrideWarningSwitch->setObjectName(
        QStringLiteral("suppressProxyOverrideWarningSwitch")
    );
    addCardRow(
        systemLayout,
        QStringLiteral("覆盖系统代理时不再提示"),
        QStringLiteral("检测到系统已有代理设置时直接接管，不再弹窗确认"),
        suppressProxyOverrideWarningSwitch,
        false
    );

    clearSystemProxyButton = makeSecondaryButton(QStringLiteral("立即清理"));
    clearSystemProxyButton->setObjectName(QStringLiteral("clearSystemProxyButton"));
    connect(clearSystemProxyButton, &QPushButton::clicked,
            this, &AppSettingsWindow::clearSystemProxyRequested);
    addCardRow(
        systemLayout,
        QStringLiteral("清理系统代理"),
        QStringLiteral("立即清除由 xTrust 写入的全局系统代理设置"),
        clearSystemProxyButton
    );

    openLogDirectoryButton = makeSecondaryButton(QStringLiteral("打开目录..."));
    openLogDirectoryButton->setObjectName(QStringLiteral("openLogDirectoryButton"));
    connect(openLogDirectoryButton, &QPushButton::clicked, this, [this]()
    {
        if (!QDesktopServices::openUrl(
                QUrl::fromLocalFile(ApplicationPaths::logDirectory())))
        {
            QMessageBox::warning(this, QStringLiteral("日志目录"), QStringLiteral("无法打开日志目录。"));
        }
    });
    addCardRow(
        systemLayout,
        QStringLiteral("日志与抓包目录"),
        QStringLiteral("查看运行日志、PCAP 抓包与 TLS 密钥调试文件"),
        openLogDirectoryButton
    );

    // 4. 配置导入与导出
    QVBoxLayout *backupLayout = nullptr;
    addCardSection(pageLayout, QStringLiteral("配置导入与导出"), backupLayout, content);

    auto *backupHeaderWidget = new QWidget;
    auto *backupHeaderLayout = new QVBoxLayout(backupHeaderWidget);
    backupHeaderLayout->setContentsMargins(16, 12, 16, 10);
    backupHeaderLayout->setSpacing(10);

    auto *backupTopRow = new QHBoxLayout;
    backupTopRow->setSpacing(8);

    auto *backupTextCol = new QVBoxLayout;
    backupTextCol->setContentsMargins(0, 0, 0, 0);
    backupTextCol->setSpacing(2);
    auto *backupTitle = new QLabel(QStringLiteral("选择要导出的 VPN 配置"), backupHeaderWidget);
    backupTitle->setProperty("role", QStringLiteral("rowTitle"));
    selectionSummaryLabel = new QLabel(QStringLiteral("已选 0 个配置"), backupHeaderWidget);
    selectionSummaryLabel->setObjectName(QStringLiteral("selectionSummaryLabel"));
    selectionSummaryLabel->setProperty("role", QStringLiteral("rowSubtitle"));
    backupTextCol->addWidget(backupTitle);
    backupTextCol->addWidget(selectionSummaryLabel);
    backupTopRow->addLayout(backupTextCol, 1);

    selectAllProfilesButton = makeSecondaryButton(QStringLiteral("全选"), backupHeaderWidget);
    selectAllProfilesButton->setObjectName(QStringLiteral("selectAllProfilesButton"));
    clearSelectionButton = makeSecondaryButton(QStringLiteral("取消全选"), backupHeaderWidget);
    clearSelectionButton->setObjectName(QStringLiteral("clearSelectionButton"));
    backupTopRow->addWidget(selectAllProfilesButton);
    backupTopRow->addWidget(clearSelectionButton);
    backupHeaderLayout->addLayout(backupTopRow);

    backupProfileListWidget = new QListWidget(backupHeaderWidget);
    backupProfileListWidget->setObjectName(QStringLiteral("backupProfileListWidget"));
    backupProfileListWidget->setSelectionMode(QAbstractItemView::NoSelection);
    backupProfileListWidget->setMinimumHeight(110);
    backupProfileListWidget->setMaximumHeight(160);
    backupHeaderLayout->addWidget(backupProfileListWidget);

    backupLayout->addWidget(backupHeaderWidget);

    includeSecretsSwitch = new ToggleSwitch;
    includeSecretsSwitch->setObjectName(QStringLiteral("includeSecretsSwitch"));
    includeSecretsSwitch->setChecked(true);
    addCardRow(
        backupLayout,
        QStringLiteral("导出时包含密码与密钥"),
        QStringLiteral("关闭后导出文件将自动剔除密码、TOTP 密钥及证书密码"),
        includeSecretsSwitch
    );

    auto *backupActionsWidget = new QWidget;
    auto *backupActionsLayout = new QHBoxLayout(backupActionsWidget);
    backupActionsLayout->setContentsMargins(0, 0, 0, 0);
    backupActionsLayout->setSpacing(8);

    importProfilesButton = makeSecondaryButton(QStringLiteral("导入配置..."), backupActionsWidget);
    importProfilesButton->setObjectName(QStringLiteral("importProfilesButton"));
    exportSelectedButton = makeSecondaryButton(QStringLiteral("导出选中..."), backupActionsWidget);
    exportSelectedButton->setObjectName(QStringLiteral("exportSelectedButton"));
    exportAllButton = makeSecondaryButton(QStringLiteral("导出全部..."), backupActionsWidget);
    exportAllButton->setObjectName(QStringLiteral("exportAllButton"));
    backupActionsLayout->addWidget(importProfilesButton);
    backupActionsLayout->addWidget(exportSelectedButton);
    backupActionsLayout->addWidget(exportAllButton);

    addCardRow(
        backupLayout,
        QStringLiteral("备份与迁移"),
        QStringLiteral("支持单个 .ini 配置及多配置 .json 合集备份"),
        backupActionsWidget
    );

    connect(backupProfileListWidget, &QListWidget::itemChanged,
            this, &AppSettingsWindow::updateSelectionControls);
    connect(selectAllProfilesButton, &QPushButton::clicked, this, [this]()
    {
        const QSignalBlocker blocker(backupProfileListWidget);
        for (int i = 0; i < backupProfileListWidget->count(); ++i)
        {
            if (QListWidgetItem *item = backupProfileListWidget->item(i))
            {
                item->setCheckState(Qt::Checked);
            }
        }
        updateSelectionControls();
    });
    connect(clearSelectionButton, &QPushButton::clicked, this, [this]()
    {
        const QSignalBlocker blocker(backupProfileListWidget);
        for (int i = 0; i < backupProfileListWidget->count(); ++i)
        {
            if (QListWidgetItem *item = backupProfileListWidget->item(i))
            {
                item->setCheckState(Qt::Unchecked);
            }
        }
        updateSelectionControls();
    });
    connect(importProfilesButton, &QPushButton::clicked,
            this, &AppSettingsWindow::importProfiles);
    connect(exportSelectedButton, &QPushButton::clicked,
            this, &AppSettingsWindow::exportSelectedProfiles);
    connect(exportAllButton, &QPushButton::clicked,
            this, &AppSettingsWindow::exportAllProfiles);

    pageLayout->addStretch(1);
    rootLayout->addWidget(scrollArea, 1);

    auto *footerDivider = makeDivider("footerDivider", this);
    footerDivider->setObjectName(QStringLiteral("footerDivider"));
    rootLayout->addWidget(footerDivider);

    auto *footerWidget = new QWidget(this);
    auto *footerLayout = new QHBoxLayout(footerWidget);
    footerLayout->setContentsMargins(24, 12, 24, 16);
    footerLayout->setSpacing(10);
    footerLayout->addStretch(1);

    cancelButton = new QPushButton(QStringLiteral("取消"), footerWidget);
    cancelButton->setObjectName(QStringLiteral("cancelButton"));
    cancelButton->setCursor(Qt::PointingHandCursor);
    footerLayout->addWidget(cancelButton);

    applyButton = new QPushButton(QStringLiteral("应用"), footerWidget);
    applyButton->setObjectName(QStringLiteral("applyButton"));
    applyButton->setCursor(Qt::PointingHandCursor);
    footerLayout->addWidget(applyButton);

    okButton = new QPushButton(QStringLiteral("确定"), footerWidget);
    okButton->setObjectName(QStringLiteral("okButton"));
    okButton->setDefault(true);
    okButton->setCursor(Qt::PointingHandCursor);
    footerLayout->addWidget(okButton);

    rootLayout->addWidget(footerWidget);
}

void AppSettingsWindow::applyColorScheme(Qt::ColorScheme scheme)
{
    QString styleSheet;
    appendStyleSheet(QStringLiteral(":/resource/settingwindow.qss"), styleSheet);
    if (scheme == Qt::ColorScheme::Dark)
    {
        appendStyleSheet(QStringLiteral(":/resource/settingwindow-dark.qss"), styleSheet);
    }
    else
    {
        appendStyleSheet(QStringLiteral(":/resource/settingwindow-light.qss"), styleSheet);
    }
    setStyleSheet(styleSheet);
}

void AppSettingsWindow::loadSettings()
{
    const ProfileManager profileManager;
    autoStartSwitch->setChecked(profileManager.autoStartEnabled());
    silentStartSwitch->setChecked(profileManager.silentStartEnabled());
    checkUpdateAfterStartSwitch->setChecked(profileManager.checkUpdateAfterStartEnabled());
    suppressProxyOverrideWarningSwitch->setChecked(
        profileManager.suppressProxyOverrideWarningEnabled()
    );

    bool showTrayIcon = profileManager.showTrayIconEnabled();
#ifdef Q_OS_MACOS
    const bool showDockIcon = profileManager.showDockIconEnabled();
    if (!showTrayIcon && !showDockIcon)
    {
        showTrayIcon = true;
    }
    if (showDockIconSwitch != nullptr)
    {
        showDockIconSwitch->setChecked(showDockIcon);
    }
#endif
    showTrayIconSwitch->setChecked(showTrayIcon);
}

void AppSettingsWindow::applySettings()
{
    ProfileManager profileManager;
    const bool oldAutoStart = profileManager.autoStartEnabled();
    const bool newAutoStart = autoStartSwitch->isChecked();
    if (oldAutoStart != newAutoStart)
    {
        AutoStart::setEnabled(newAutoStart);
    }
    profileManager.setAutoStartEnabled(newAutoStart);
    profileManager.setSilentStartEnabled(silentStartSwitch->isChecked());
    profileManager.setCheckUpdateAfterStartEnabled(checkUpdateAfterStartSwitch->isChecked());
    profileManager.setSuppressProxyOverrideWarningEnabled(
        suppressProxyOverrideWarningSwitch->isChecked()
    );

    bool showTrayIcon = showTrayIconSwitch->isChecked();
#ifdef Q_OS_MACOS
    const bool showDockIcon = showDockIconSwitch->isChecked();
    if (!showTrayIcon && !showDockIcon)
    {
        showTrayIcon = true;
    }
    profileManager.setShowDockIconEnabled(showDockIcon);
#endif
    profileManager.setShowTrayIconEnabled(showTrayIcon);
}

void AppSettingsWindow::refreshProfilesList()
{
    if (backupProfileListWidget == nullptr)
    {
        return;
    }

    const QStringList previouslyChecked = checkedProfileIds();
    const bool hadItems = backupProfileListWidget->count() > 0;

    const QSignalBlocker blocker(backupProfileListWidget);
    backupProfileListWidget->clear();

    if (profileService == nullptr)
    {
        updateSelectionControls();
        return;
    }

    const QStringList allIds = profileService->allProfileIds();
    const QString currentId = profileService->currentProfileId();
    for (const QString &profileId : allIds)
    {
        QSettings *profileSettings = profileService->settingsFor(profileId);
        const QString serverAddress = profileSettings != nullptr
            ? profileSettings->value("VPN/ServerAddress").toString().trimmed()
            : QString();
        const QString display = profileService->displayName(profileId);
        const QString label = serverAddress.isEmpty()
            ? display
            : QStringLiteral("%1  (%2)").arg(display, serverAddress);

        auto *item = new QListWidgetItem(label, backupProfileListWidget);
        item->setData(Qt::UserRole, profileId);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);

        bool checked = false;
        if (hadItems)
        {
            checked = previouslyChecked.contains(profileId);
        }
        else
        {
            checked = (profileId == currentId) || (currentId.isEmpty() && allIds.size() == 1);
        }
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    }

    const bool usesOverride = profileService->usesOverrideConfiguration();
    importProfilesButton->setEnabled(!usesOverride);
    importProfilesButton->setToolTip(
        usesOverride ? QStringLiteral("使用自定义配置参数启动时不支持导入配置") : QString()
    );

    updateSelectionControls();
}

void AppSettingsWindow::updateSelectionControls()
{
    const int totalCount = backupProfileListWidget != nullptr ? backupProfileListWidget->count() : 0;
    const int selectedCount = checkedProfileIds().size();

    if (selectionSummaryLabel != nullptr)
    {
        selectionSummaryLabel->setText(
            totalCount == 0
                ? QStringLiteral("暂无可导出的 VPN 配置")
                : QStringLiteral("已选 %1 / %2 个配置").arg(selectedCount).arg(totalCount)
        );
    }
    if (selectAllProfilesButton != nullptr)
    {
        selectAllProfilesButton->setEnabled(totalCount > 0 && selectedCount < totalCount);
    }
    if (clearSelectionButton != nullptr)
    {
        clearSelectionButton->setEnabled(selectedCount > 0);
    }
    if (exportSelectedButton != nullptr)
    {
        exportSelectedButton->setEnabled(selectedCount > 0);
    }
    if (exportAllButton != nullptr)
    {
        exportAllButton->setEnabled(totalCount > 0);
    }
}

QStringList AppSettingsWindow::checkedProfileIds() const
{
    QStringList ids;
    if (backupProfileListWidget == nullptr)
    {
        return ids;
    }
    for (int i = 0; i < backupProfileListWidget->count(); ++i)
    {
        const QListWidgetItem *item = backupProfileListWidget->item(i);
        if (item != nullptr && item->checkState() == Qt::Checked)
        {
            ids.append(item->data(Qt::UserRole).toString());
        }
    }
    return ids;
}

void AppSettingsWindow::exportProfiles(
    const QStringList &profileIds,
    const QString &defaultFileBaseName
)
{
    if (profileService == nullptr || profileIds.isEmpty())
    {
        return;
    }

    const bool singleProfile = profileIds.size() == 1;
    const bool includeSecrets = includeSecretsSwitch != nullptr && includeSecretsSwitch->isChecked();
    const QString docsDir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);

    QString defaultPath;
    QString filter;
    if (singleProfile)
    {
        defaultPath = docsDir + "/" + defaultFileBaseName + ".ini";
        filter = QStringLiteral("INI 配置 (*.ini);;xTrust 多配置备份 (*.json)");
    }
    else
    {
        defaultPath = docsDir + "/xTrust-profiles-backup.json";
        filter = QStringLiteral("xTrust 多配置备份 (*.json)");
    }

    QString selectedFilter;
    QString filePath = QFileDialog::getSaveFileName(
        this,
        singleProfile ? QStringLiteral("导出配置") : QStringLiteral("批量导出配置"),
        defaultPath,
        filter,
        &selectedFilter
    );
    if (filePath.isEmpty())
    {
        return;
    }

    const bool exportAsIni = singleProfile
        && filePath.endsWith(QStringLiteral(".ini"), Qt::CaseInsensitive);
    if (singleProfile
        && !exportAsIni
        && !filePath.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
    {
        if (selectedFilter.contains(QStringLiteral(".json"), Qt::CaseInsensitive))
        {
            filePath += QStringLiteral(".json");
        }
        else
        {
            filePath += QStringLiteral(".ini");
        }
    }
    else if (!singleProfile && !filePath.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
    {
        filePath += QStringLiteral(".json");
    }

    QString errorMessage;
    bool ok = false;
    if (singleProfile && filePath.endsWith(QStringLiteral(".ini"), Qt::CaseInsensitive))
    {
        QSettings *source = profileService->settingsFor(profileIds.first());
        if (source == nullptr)
        {
            QMessageBox::warning(this, QStringLiteral("导出失败"), QStringLiteral("无法读取选中的配置。"));
            return;
        }
        source->sync();
        ok = ProfileBackup::exportSingleIni(*source, filePath, includeSecrets, &errorMessage);
    }
    else
    {
        QList<ProfileBackupItem> items;
        for (const QString &id : profileIds)
        {
            QSettings *source = profileService->settingsFor(id);
            if (source == nullptr)
            {
                continue;
            }
            source->sync();
            items.append({id, ProfileBackup::readSettings(*source, includeSecrets)});
        }
        ok = ProfileBackup::exportBundleJson(items, filePath, includeSecrets, &errorMessage);
    }

    if (!ok)
    {
        QMessageBox::warning(
            this,
            QStringLiteral("导出失败"),
            errorMessage.isEmpty() ? QStringLiteral("无法保存导出文件。") : errorMessage
        );
        return;
    }

    QMessageBox::information(
        this,
        QStringLiteral("导出成功"),
        QStringLiteral("已成功导出 %1 个配置至：\n%2").arg(profileIds.size()).arg(filePath)
    );
}

void AppSettingsWindow::exportSelectedProfiles()
{
    const QStringList selected = checkedProfileIds();
    if (selected.isEmpty())
    {
        return;
    }
    exportProfiles(
        selected,
        selected.size() == 1 ? selected.first() : QStringLiteral("xTrust-profiles-backup")
    );
}

void AppSettingsWindow::exportAllProfiles()
{
    if (profileService == nullptr)
    {
        return;
    }
    const QStringList allIds = profileService->allProfileIds();
    if (allIds.isEmpty())
    {
        return;
    }
    exportProfiles(
        allIds,
        allIds.size() == 1 ? allIds.first() : QStringLiteral("xTrust-profiles-backup")
    );
}

void AppSettingsWindow::importProfiles()
{
    if (profileService == nullptr || profileService->usesOverrideConfiguration())
    {
        return;
    }

    const QString filePath = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("导入配置备份"),
        QStandardPaths::writableLocation(QStandardPaths::HomeLocation),
        QStringLiteral("xTrust 备份与配置 (*.json *.ini);;所有文件 (*.*)")
    );
    if (filePath.isEmpty())
    {
        return;
    }

    QList<ProfileBackupItem> items;
    QString errorMessage;
    if (!ProfileBackup::inspectBackupFile(filePath, items, &errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("导入失败"),
            errorMessage.isEmpty() ? QStringLiteral("无法读取所选备份文件。") : errorMessage
        );
        return;
    }

    QStringList importedIds;
    for (const ProfileBackupItem &item : items)
    {
        const QString createdId = profileService->createBlankProfile(item.profileId);
        if (createdId.isEmpty())
        {
            continue;
        }
        if (QSettings *target = profileService->settingsFor(createdId))
        {
            ProfileBackup::applyImportedItem(item, *target);
            importedIds.append(createdId);
        }
    }

    if (importedIds.isEmpty())
    {
        QMessageBox::warning(this, QStringLiteral("导入失败"), QStringLiteral("未能创建任何新配置。"));
        return;
    }

    refreshProfilesList();
    emit profilesImported(importedIds);

    QMessageBox::information(
        this,
        QStringLiteral("导入成功"),
        QStringLiteral("已导入 %1 个配置：%2")
            .arg(importedIds.size())
            .arg(importedIds.join(QStringLiteral("、")))
    );
}
