#include "presentation/dialogs/settingwindow/settingwindow.h"

#include <QAbstractSpinBox>
#include <QButtonGroup>
#include <QComboBox>
#include <QDesktopServices>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleHints>
#include <QUrl>
#include <QVBoxLayout>

#include "application/applicationconstants.h"
#include "application/defaultsettings.h"
#include "infrastructure/platform/autostart.h"
#include "infrastructure/settings/profilemanager.h"
#include "infrastructure/storage/applicationpaths.h"
#include "presentation/dialogs/authinfowindow/authinfowindow.h"
#include "presentation/dialogs/extrasettingwindow/extrasettingwindow.h"
#include "presentation/presentationhelpers.h"
#include "presentation/widgets/toggleswitch.h"

namespace
{
constexpr int StandardFieldWidth = 260;
constexpr int StandardSpinBoxWidth = 116;
constexpr int InlineSpinBoxWidth = 96;

class WheelIgnoreFilter : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        Q_UNUSED(watched);
        if (event->type() == QEvent::Wheel)
        {
            event->ignore();
            return true;
        }
        return false;
    }
};

void configureSpinBox(QSpinBox *spinBox, int width, QObject *wheelFilter)
{
    if (spinBox == nullptr)
    {
        return;
    }
    spinBox->setButtonSymbols(QAbstractSpinBox::NoButtons);
    spinBox->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    spinBox->setFocusPolicy(Qt::StrongFocus);
    spinBox->setFixedWidth(width);
    if (wheelFilter != nullptr)
    {
        spinBox->installEventFilter(wheelFilter);
    }
}

QWidget *wrapSpinBoxWithUnit(QSpinBox *spinBox, const QString &unit)
{
    auto *container = new QWidget;
    auto *layout = new QHBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    spinBox->setParent(container);
    auto *unitLabel = new QLabel(unit, container);
    unitLabel->setProperty("role", QStringLiteral("rowMeta"));

    layout->addWidget(spinBox);
    layout->addWidget(unitLabel);
    return container;
}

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
    QWidget *parent,
    QWidget **outWrapper = nullptr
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
    if (outWrapper != nullptr)
    {
        *outWrapper = wrapper;
    }
    return card;
}

QWidget *addCardRow(
    QVBoxLayout *cardLayout,
    const QString &title,
    const QString &subtitle,
    QWidget *controlWidget,
    bool withTopDivider = true,
    int controlFixedWidth = 0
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
        if (controlFixedWidth > 0)
        {
            controlWidget->setFixedWidth(controlFixedWidth);
        }
        rowLayout->addWidget(controlWidget, 0, Qt::AlignVCenter | Qt::AlignRight);
    }

    cardLayout->addWidget(rowWidget);
    return rowWidget;
}

QWidget *makeSecretField(
    QLineEdit *&lineEdit,
    QPushButton *&revealButton,
    const QString &placeholder,
    QWidget *parent
)
{
    auto *container = new QWidget(parent);
    container->setFixedWidth(StandardFieldWidth);
    auto *layout = new QHBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    lineEdit = new QLineEdit(container);
    lineEdit->setEchoMode(QLineEdit::Password);
    lineEdit->setPlaceholderText(placeholder);

    revealButton = new QPushButton(QStringLiteral("显示"), container);
    revealButton->setProperty("role", QStringLiteral("inlineIconButton"));
    revealButton->setCheckable(true);
    revealButton->setCursor(Qt::PointingHandCursor);
    revealButton->setFocusPolicy(Qt::NoFocus);

    QObject::connect(revealButton, &QPushButton::toggled, container,
                     [lineEdit, revealButton](bool visible)
                     {
                         lineEdit->setEchoMode(
                             visible ? QLineEdit::Normal : QLineEdit::Password
                         );
                         revealButton->setText(
                             visible ? QStringLiteral("隐藏") : QStringLiteral("显示")
                         );
                     });

    layout->addWidget(lineEdit, 1);
    layout->addWidget(revealButton, 0);
    return container;
}

QWidget *createScrollablePage(QWidget *parent, QVBoxLayout *&outContentLayout)
{
    auto *scrollArea = new QScrollArea(parent);
    scrollArea->setObjectName(QStringLiteral("settingsScrollArea"));
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    if (scrollArea->viewport() != nullptr)
    {
        scrollArea->viewport()->setObjectName(QStringLiteral("settingsScrollAreaViewport"));
    }

    auto *content = new QWidget(scrollArea);
    content->setProperty("role", QStringLiteral("settingsPage"));
    outContentLayout = new QVBoxLayout(content);
    outContentLayout->setContentsMargins(24, 16, 24, 24);
    outContentLayout->setSpacing(18);

    scrollArea->setWidget(content);
    return scrollArea;
}

QPushButton *makeSecondaryButton(const QString &text, QWidget *parent = nullptr)
{
    auto *button = new QPushButton(text, parent);
    button->setProperty("role", QStringLiteral("secondaryButton"));
    button->setCursor(Qt::PointingHandCursor);
    return button;
}
} // namespace

SettingWindow::SettingWindow(
    QWidget *parent,
    QSettings *inputSettings,
    const QString &profileId,
    const QString &displayName,
    bool sessionActive
)
    : QDialog(parent, Qt::Window),
      settings(inputSettings),
      profileId(profileId),
      hasProfileSettings(inputSettings != nullptr)
{
    setObjectName(QStringLiteral("SettingWindow"));
    setAttribute(Qt::WA_DeleteOnClose);
    resize(640, 700);
    setMinimumSize(580, 540);

    const QString effectiveTitle = !hasProfileSettings
        ? QStringLiteral("应用设置")
        : (!displayName.isEmpty()
               ? displayName
               : (profileId.isEmpty() ? QStringLiteral("默认") : profileId));
    setWindowTitle(
        hasProfileSettings
            ? QStringLiteral("偏好设置 — %1").arg(effectiveTitle)
            : QStringLiteral("偏好设置")
    );

    wheelFilter = new WheelIgnoreFilter(this);
    buildUi(effectiveTitle, sessionActive);

    QStyleHints *styleHints = QGuiApplication::styleHints();
    applyColorScheme(styleHints->colorScheme());
    connect(styleHints, &QStyleHints::colorSchemeChanged,
            this, &SettingWindow::applyColorScheme);

    loadSettings();

    // Global appearance toggles anti-lockout on macOS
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

    // Shortcuts
    auto *applyShortcut = new QShortcut(QKeySequence::Save, this);
    connect(applyShortcut, &QShortcut::activated, this, [this]()
    {
        if (applyButton != nullptr && applyButton->isEnabled())
        {
            applyButton->click();
        }
    });

    // Footer buttons
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(applyButton, &QPushButton::clicked, this, [this]()
    {
        if (shouldCheckCredential()
            && !PresentationHelpers::confirmCredentials(
                   usernameLineEdit->text(),
                   passwordLineEdit->text()))
        {
            return;
        }
        if (isAuthSettingChanged())
        {
            ApplicationPaths::clearClientData(this->profileId);
        }
        applySettings();
        loadSettings();
        emit settingsApplied(this->profileId);
    });
    connect(okButton, &QPushButton::clicked, this, [this]()
    {
        if (shouldCheckCredential()
            && !PresentationHelpers::confirmCredentials(
                   usernameLineEdit->text(),
                   passwordLineEdit->text()))
        {
            return;
        }
        if (isAuthSettingChanged())
        {
            ApplicationPaths::clearClientData(this->profileId);
        }
        applySettings();
        emit settingsApplied(this->profileId);
        accept();
    });
}

SettingWindow::~SettingWindow() = default;

void SettingWindow::buildUi(const QString &displayName, bool sessionActive)
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    // Header
    auto *headerWidget = new QWidget(this);
    headerWidget->setObjectName(QStringLiteral("settingsHeaderWidget"));
    auto *headerLayout = new QVBoxLayout(headerWidget);
    headerLayout->setContentsMargins(24, 14, 24, 12);
    headerLayout->setSpacing(4);

    auto *titleLabel = new QLabel(
        hasProfileSettings
            ? QStringLiteral("设置 · %1").arg(displayName)
            : QStringLiteral("应用设置"),
        headerWidget
    );
    titleLabel->setObjectName(QStringLiteral("settingsTitleLabel"));
    headerLayout->addWidget(titleLabel);

    auto *subtitleLabel = new QLabel(
        hasProfileSettings
            ? QStringLiteral("调整 xTrust 全局外观与当前 VPN 配置参数")
            : QStringLiteral("当前暂无 VPN 配置，可先在此调整全局外观与后台运行选项"),
        headerWidget
    );
    subtitleLabel->setObjectName(QStringLiteral("settingsSubtitleLabel"));
    headerLayout->addWidget(subtitleLabel);

    rootLayout->addWidget(headerWidget);

    auto *headerDivider = makeDivider("headerDivider", this);
    headerDivider->setObjectName(QStringLiteral("headerDivider"));
    rootLayout->addWidget(headerDivider);

    // Optional session active banner
    if (hasProfileSettings && sessionActive)
    {
        auto *bannerWrap = new QWidget(this);
        auto *bannerWrapLayout = new QVBoxLayout(bannerWrap);
        bannerWrapLayout->setContentsMargins(24, 12, 24, 0);

        auto *banner = new QFrame(bannerWrap);
        banner->setObjectName(QStringLiteral("sessionWarningBanner"));
        auto *bannerLayout = new QHBoxLayout(banner);
        bannerLayout->setContentsMargins(12, 8, 12, 8);

        auto *bannerLabel = new QLabel(
            QStringLiteral("提示：当前配置正在连接中，修改端口、服务器或认证方式将在断开重连后生效。"),
            banner
        );
        bannerLabel->setObjectName(QStringLiteral("sessionWarningLabel"));
        bannerLabel->setWordWrap(true);
        bannerLayout->addWidget(bannerLabel);

        bannerWrapLayout->addWidget(banner);
        rootLayout->addWidget(bannerWrap);
    }

    // Centered top segmented control
    auto *segmentWrap = new QWidget(this);
    auto *segmentWrapLayout = new QHBoxLayout(segmentWrap);
    segmentWrapLayout->setContentsMargins(24, 14, 24, 2);

    auto *segmentBar = new QFrame(segmentWrap);
    segmentBar->setObjectName(QStringLiteral("topSegmentBar"));
    auto *segmentBarLayout = new QHBoxLayout(segmentBar);
    segmentBarLayout->setContentsMargins(3, 3, 3, 3);
    segmentBarLayout->setSpacing(2);

    auto *segmentGroup = new QButtonGroup(this);
    segmentGroup->setExclusive(true);

    const QStringList tabTitles = {
        QStringLiteral("通用"),
        QStringLiteral("认证"),
        QStringLiteral("网络"),
        QStringLiteral("调试")
    };
    for (int i = 0; i < tabTitles.size(); ++i)
    {
        auto *btn = new QPushButton(tabTitles.at(i), segmentBar);
        btn->setProperty("role", QStringLiteral("topSegmentButton"));
        btn->setCheckable(true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFocusPolicy(Qt::NoFocus);
        if (i > 0 && !hasProfileSettings)
        {
            btn->setEnabled(false);
        }
        segmentGroup->addButton(btn, i);
        segmentBarLayout->addWidget(btn);
        segmentButtons.append(btn);
        connect(btn, &QPushButton::clicked, this, [this, i]()
        {
            setCurrentTab(i);
        });
    }

    segmentWrapLayout->addStretch(1);
    segmentWrapLayout->addWidget(segmentBar);
    segmentWrapLayout->addStretch(1);
    rootLayout->addWidget(segmentWrap);

    // Stacked pages
    pageStack = new QStackedWidget(this);
    pageStack->addWidget(createGeneralPage());
    pageStack->addWidget(createAuthPage());
    pageStack->addWidget(createNetworkPage());
    pageStack->addWidget(createDebugPage());
    rootLayout->addWidget(pageStack, 1);

    setCurrentTab(0);

    // Footer divider & buttons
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

QWidget *SettingWindow::createGeneralPage()
{
    QVBoxLayout *pageLayout = nullptr;
    QWidget *scroll = createScrollablePage(pageStack, pageLayout);

    // 1. Global appearance & background
    QVBoxLayout *appearanceLayout = nullptr;
    addCardSection(pageLayout, QStringLiteral("外观与后台（全局）"), appearanceLayout, scroll);

    autoStartSwitch = new ToggleSwitch;
    autoStartSwitch->setObjectName(QStringLiteral("autoStartSwitch"));
    addCardRow(
        appearanceLayout,
        QStringLiteral("开机自启动"),
        QStringLiteral("登录系统时自动启动 xTrust"),
        autoStartSwitch,
        false
    );

    silentStartSwitch = new ToggleSwitch;
    silentStartSwitch->setObjectName(QStringLiteral("silentStartSwitch"));
    addCardRow(
        appearanceLayout,
        QStringLiteral("静默启动"),
        QStringLiteral("启动后不弹出主窗口，直接驻留后台"),
        silentStartSwitch
    );

    showTrayIconSwitch = new ToggleSwitch;
    showTrayIconSwitch->setObjectName(QStringLiteral("showTrayIconSwitch"));
#ifdef Q_OS_MACOS
    addCardRow(
        appearanceLayout,
        QStringLiteral("在菜单栏显示图标"),
        QStringLiteral("在顶部菜单栏快速切换 VPN、查看状态与唤出主窗口"),
        showTrayIconSwitch
    );

    showDockIconSwitch = new ToggleSwitch;
    showDockIconSwitch->setObjectName(QStringLiteral("showDockIconSwitch"));
    dockIconRow = addCardRow(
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
        showTrayIconSwitch
    );
#endif

    // 2. Profile connection & proxy
    QVBoxLayout *connectionLayout = nullptr;
    addCardSection(
        pageLayout,
        QStringLiteral("连接与代理（当前配置）"),
        connectionLayout,
        scroll,
        &connectionSectionContainer
    );

    connectAfterStartSwitch = new ToggleSwitch;
    connectAfterStartSwitch->setObjectName(QStringLiteral("connectAfterStartSwitch"));
    addCardRow(
        connectionLayout,
        QStringLiteral("启动后自动连接"),
        QStringLiteral("打开 xTrust 时自动启动此配置"),
        connectAfterStartSwitch,
        false
    );

    checkUpdateAfterStartSwitch = new ToggleSwitch;
    checkUpdateAfterStartSwitch->setObjectName(QStringLiteral("checkUpdateAfterStartSwitch"));
    addCardRow(
        connectionLayout,
        QStringLiteral("自动检查更新"),
        QStringLiteral("启动时检查 GitHub Releases 新版本"),
        checkUpdateAfterStartSwitch
    );

    autoSetProxySwitch = new ToggleSwitch;
    autoSetProxySwitch->setObjectName(QStringLiteral("autoSetProxySwitch"));
    addCardRow(
        connectionLayout,
        QStringLiteral("自动设置系统代理"),
        QStringLiteral("连接成功后自动写入系统代理配置，如使用 Surge 建议关闭"),
        autoSetProxySwitch
    );

    suppressProxyOverrideWarningSwitch = new ToggleSwitch;
    suppressProxyOverrideWarningSwitch->setObjectName(
        QStringLiteral("suppressProxyOverrideWarningSwitch")
    );
    addCardRow(
        connectionLayout,
        QStringLiteral("覆盖系统代理时不再提示"),
        QStringLiteral("多配置接管系统代理时不弹窗确认"),
        suppressProxyOverrideWarningSwitch
    );

    auto *reconnectControl = new QWidget;
    auto *reconnectControlLayout = new QHBoxLayout(reconnectControl);
    reconnectControlLayout->setContentsMargins(0, 0, 0, 0);
    reconnectControlLayout->setSpacing(6);
    reconnectTimeSpinBox = new QSpinBox(reconnectControl);
    reconnectTimeSpinBox->setObjectName(QStringLiteral("reconnectTimeSpinBox"));
    reconnectTimeSpinBox->setRange(1, 86400);
    reconnectTimeSpinBox->setEnabled(false);
    configureSpinBox(reconnectTimeSpinBox, InlineSpinBoxWidth, wheelFilter);
    auto *reconnectUnitLabel = new QLabel(QStringLiteral("秒"), reconnectControl);
    reconnectUnitLabel->setProperty("role", QStringLiteral("rowMeta"));
    autoReconnectSwitch = new ToggleSwitch(reconnectControl);
    autoReconnectSwitch->setObjectName(QStringLiteral("autoReconnectSwitch"));
    connect(autoReconnectSwitch, &QAbstractButton::toggled,
            reconnectTimeSpinBox, &QWidget::setEnabled);
    reconnectControlLayout->addWidget(reconnectTimeSpinBox);
    reconnectControlLayout->addWidget(reconnectUnitLabel);
    reconnectControlLayout->addSpacing(6);
    reconnectControlLayout->addWidget(autoReconnectSwitch);
    addCardRow(
        connectionLayout,
        QStringLiteral("断线自动重连"),
        QStringLiteral("异常断开或会话过期时按设定间隔重连"),
        reconnectControl
    );

    systemProxyBypassLineEdit = new QLineEdit;
    systemProxyBypassLineEdit->setObjectName(QStringLiteral("systemProxyBypassLineEdit"));
    systemProxyBypassLineEdit->setPlaceholderText(QStringLiteral("用半角分号 ; 分隔"));
    addCardRow(
        connectionLayout,
        QStringLiteral("系统代理排除地址"),
        QStringLiteral("不经过系统代理直连的域名或网段"),
        systemProxyBypassLineEdit,
        true,
        StandardFieldWidth
    );

    // 3. Profile file management
    QVBoxLayout *profileLayout = nullptr;
    addCardSection(
        pageLayout,
        QStringLiteral("配置文件"),
        profileLayout,
        scroll,
        &profileSectionContainer
    );

    configVersionLabel = new QLabel;
    configVersionLabel->setProperty("role", QStringLiteral("rowMeta"));
    configVersionLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    addCardRow(
        profileLayout,
        QStringLiteral("配置版本信息"),
        QStringLiteral("用于兼容性检查与自动配置升级"),
        configVersionLabel,
        false
    );

    auto *profileButtonsWidget = new QWidget;
    auto *profileButtonsLayout = new QHBoxLayout(profileButtonsWidget);
    profileButtonsLayout->setContentsMargins(0, 0, 0, 0);
    profileButtonsLayout->setSpacing(8);
    importPushButton = makeSecondaryButton(QStringLiteral("导入..."), profileButtonsWidget);
    exportPushButton = makeSecondaryButton(QStringLiteral("导出..."), profileButtonsWidget);
    resetDefaultPushButton = makeSecondaryButton(QStringLiteral("恢复默认"), profileButtonsWidget);
    profileButtonsLayout->addWidget(importPushButton);
    profileButtonsLayout->addWidget(exportPushButton);
    profileButtonsLayout->addWidget(resetDefaultPushButton);
    addCardRow(
        profileLayout,
        QStringLiteral("配置文件管理"),
        QStringLiteral("导出备份当前配置或从 ini 文件恢复"),
        profileButtonsWidget
    );

    connect(resetDefaultPushButton, &QPushButton::clicked, this, [this]()
    {
        if (settings == nullptr)
        {
            return;
        }
        if (QMessageBox::warning(
                this,
                QStringLiteral("警告"),
                QStringLiteral("将会重置当前配置的所有设置，是否继续？"),
                QMessageBox::Ok | QMessageBox::Cancel)
            == QMessageBox::Ok)
        {
            settings->clear();
            DefaultSettings::reset(*settings);
            settings->sync();
            loadSettings();
            emit settingsApplied(this->profileId);
        }
    });
    connect(importPushButton, &QPushButton::clicked, this, [this]()
    {
        if (settings == nullptr)
        {
            return;
        }
        const QString filename = QFileDialog::getOpenFileName(
            this,
            QStringLiteral("选择配置文件"),
            QStandardPaths::writableLocation(QStandardPaths::HomeLocation),
            QStringLiteral("Config Ini(*.ini);;All Files(*.*)")
        );
        if (filename.isEmpty())
        {
            return;
        }
        QSettings newSettings(filename, QSettings::IniFormat);
        for (const QString &key : newSettings.allKeys())
        {
            settings->setValue(key, newSettings.value(key));
        }
        settings->sync();
        loadSettings();
        emit settingsApplied(this->profileId);
    });
    connect(exportPushButton, &QPushButton::clicked, this, [this]()
    {
        if (settings == nullptr)
        {
            return;
        }
        const QString filename = QFileDialog::getSaveFileName(
            this,
            QStringLiteral("选择保存位置"),
            QStandardPaths::writableLocation(QStandardPaths::HomeLocation),
            QStringLiteral("Config Ini(*.ini);;All Files(*.*)")
        );
        if (filename.isEmpty())
        {
            return;
        }
        settings->sync();
        if (QFile::exists(filename))
        {
            QFile::remove(filename);
        }
        QFile::copy(settings->fileName(), filename);
    });

    if (!hasProfileSettings)
    {
        connectionSectionContainer->hide();
        profileSectionContainer->hide();
    }

    pageLayout->addStretch(1);
    return scroll;
}

QWidget *SettingWindow::createAuthPage()
{
    QVBoxLayout *pageLayout = nullptr;
    QWidget *scroll = createScrollablePage(pageStack, pageLayout);

    // 1. Protocol & Auth type
    QVBoxLayout *protocolLayout = nullptr;
    addCardSection(pageLayout, QStringLiteral("协议与认证方式"), protocolLayout, scroll);

    auto *protocolSegment = new QFrame;
    protocolSegment->setObjectName(QStringLiteral("inlineSegmentBar"));
    auto *protocolSegmentLayout = new QHBoxLayout(protocolSegment);
    protocolSegmentLayout->setContentsMargins(3, 3, 3, 3);
    protocolSegmentLayout->setSpacing(2);
    auto *protocolGroup = new QButtonGroup(this);
    protocolGroup->setExclusive(true);

    atrustSegmentButton = new QPushButton(QStringLiteral("aTrust"), protocolSegment);
    atrustSegmentButton->setProperty("role", QStringLiteral("inlineSegmentButton"));
    atrustSegmentButton->setCheckable(true);
    atrustSegmentButton->setFocusPolicy(Qt::NoFocus);
    atrustSegmentButton->setCursor(Qt::PointingHandCursor);

    easyconnectSegmentButton = new QPushButton(QStringLiteral("EasyConnect"), protocolSegment);
    easyconnectSegmentButton->setProperty("role", QStringLiteral("inlineSegmentButton"));
    easyconnectSegmentButton->setCheckable(true);
    easyconnectSegmentButton->setFocusPolicy(Qt::NoFocus);
    easyconnectSegmentButton->setCursor(Qt::PointingHandCursor);

    protocolGroup->addButton(atrustSegmentButton);
    protocolGroup->addButton(easyconnectSegmentButton);
    protocolSegmentLayout->addWidget(atrustSegmentButton);
    protocolSegmentLayout->addWidget(easyconnectSegmentButton);

    connect(atrustSegmentButton, &QPushButton::toggled,
            this, &SettingWindow::updateProtocolControls);

    addCardRow(
        protocolLayout,
        QStringLiteral("VPN 协议"),
        QStringLiteral("根据学校或企业 VPN 服务端类型选择对应协议"),
        protocolSegment,
        false
    );

    // 2. aTrust Auth discovery & manual parameters
    QVBoxLayout *atrustLayout = nullptr;
    atrustAuthCard = addCardSection(
        pageLayout,
        QStringLiteral("aTrust 认证配置"),
        atrustLayout,
        scroll
    );

    authSelectPushButton = makeSecondaryButton(QStringLiteral("自动获取认证方式..."));
    addCardRow(
        atrustLayout,
        QStringLiteral("服务器认证探测"),
        QStringLiteral("向服务端查询可用的登录域与认证方式"),
        authSelectPushButton,
        false
    );

    manualConfigSwitch = new ToggleSwitch;
    manualConfigSwitch->setObjectName(QStringLiteral("manualConfigSwitch"));
    connect(manualConfigSwitch, &QAbstractButton::toggled,
            this, &SettingWindow::updateManualAuthControls);
    addCardRow(
        atrustLayout,
        QStringLiteral("手动指定认证参数"),
        QStringLiteral("开启后可手动修改认证方式、登录域和单点登录地址"),
        manualConfigSwitch
    );

    authTypeComboBox = new QComboBox;
    authTypeComboBox->setObjectName(QStringLiteral("authTypeComboBox"));
    authTypeComboBox->setFocusPolicy(Qt::StrongFocus);
    authTypeComboBox->installEventFilter(wheelFilter);
    authTypeComboBox->addItem(QStringLiteral("密码认证"), QStringLiteral("psw"));
    authTypeComboBox->addItem(QStringLiteral("短信验证码"), QStringLiteral("smsCheckCode"));
    authTypeComboBox->addItem(QStringLiteral("CAS 单点登录"), QStringLiteral("cas"));
    authTypeComboBox->addItem(QStringLiteral("OAuth2 单点登录"), QStringLiteral("httpsOauth2"));
    connect(authTypeComboBox, &QComboBox::currentIndexChanged, this, [this](int)
    {
        updateManualAuthControls();
        updateSsoAutoLoginControls();
    });
    addCardRow(
        atrustLayout,
        QStringLiteral("认证方式"),
        QString(),
        authTypeComboBox,
        true,
        StandardFieldWidth
    );

    loginDomainLineEdit = new QLineEdit;
    loginDomainLineEdit->setObjectName(QStringLiteral("loginDomainLineEdit"));
    loginDomainLineEdit->setPlaceholderText(QStringLiteral("留空或自动获取（默认 local）"));
    addCardRow(
        atrustLayout,
        QStringLiteral("登录域"),
        QStringLiteral("aTrust 服务端配置的认证域标识"),
        loginDomainLineEdit,
        true,
        StandardFieldWidth
    );

    loginUrlLineEdit = new QLineEdit;
    loginUrlLineEdit->setObjectName(QStringLiteral("loginUrlLineEdit"));
    loginUrlLineEdit->setPlaceholderText(QStringLiteral("留空自动探测"));
    addCardRow(
        atrustLayout,
        QStringLiteral("单点登录 URL"),
        QStringLiteral("CAS / OAuth2 单点登录入口地址"),
        loginUrlLineEdit,
        true,
        StandardFieldWidth
    );

    auto *phoneWidget = new QWidget;
    auto *phoneLayout = new QHBoxLayout(phoneWidget);
    phoneLayout->setContentsMargins(0, 0, 0, 0);
    phoneLayout->setSpacing(6);
    countryCodeLineEdit = new QLineEdit(phoneWidget);
    countryCodeLineEdit->setObjectName(QStringLiteral("countryCodeLineEdit"));
    countryCodeLineEdit->setMaximumWidth(64);
    countryCodeLineEdit->setPlaceholderText(QStringLiteral("86"));
    auto *dashLabel = new QLabel(QStringLiteral("-"), phoneWidget);
    phoneNumberLineEdit = new QLineEdit(phoneWidget);
    phoneNumberLineEdit->setObjectName(QStringLiteral("phoneNumberLineEdit"));
    phoneNumberLineEdit->setPlaceholderText(QStringLiteral("手机号码"));
    phoneLayout->addWidget(countryCodeLineEdit);
    phoneLayout->addWidget(dashLabel);
    phoneLayout->addWidget(phoneNumberLineEdit, 1);
    addCardRow(
        atrustLayout,
        QStringLiteral("短信验证手机号"),
        QStringLiteral("仅在选择「短信验证码」方式时启用"),
        phoneWidget,
        true,
        StandardFieldWidth
    );

    connect(authSelectPushButton, &QPushButton::clicked, this, [this]()
    {
        if (authInfoWindow != nullptr)
        {
            authInfoWindow->close();
        }
        authInfoWindow = new AuthInfoWindow(this);
        connect(authInfoWindow, &AuthInfoWindow::finishAuthInfo, this,
                [this](const QString &authType, const QString &loginDomain, const QString &loginUrl)
                {
                    if (authType == "auth/cas")
                    {
                        authTypeComboBox->setCurrentIndex(2);
                        loginUrlLineEdit->setText(loginUrl);
                    }
                    else if (authType == "auth/httpsOauth2")
                    {
                        authTypeComboBox->setCurrentIndex(3);
                        loginUrlLineEdit->setText(loginUrl);
                    }
                    else if (authType == "auth/smsCheckCode")
                    {
                        authTypeComboBox->setCurrentIndex(1);
                    }
                    else
                    {
                        authTypeComboBox->setCurrentIndex(0);
                    }
                    loginDomainLineEdit->setText(loginDomain);
                });
        authInfoWindow->fetchAuthInfo(
            serverAddressLineEdit->text(),
            serverPortSpinBox->value()
        );
        authInfoWindow->show();
    });

    // 3. Credentials
    QVBoxLayout *credentialLayout = nullptr;
    addCardSection(pageLayout, QStringLiteral("账号与凭据"), credentialLayout, scroll);

    usernameLineEdit = new QLineEdit;
    usernameLineEdit->setObjectName(QStringLiteral("usernameLineEdit"));
    usernameLineEdit->setPlaceholderText(QStringLiteral("学号 / 工号 / 账号"));
    addCardRow(
        credentialLayout,
        QStringLiteral("用户名"),
        QString(),
        usernameLineEdit,
        false,
        StandardFieldWidth
    );

    QWidget *passwordField = makeSecretField(
        passwordLineEdit,
        passwordRevealButton,
        QStringLiteral("登录密码（可选保存）"),
        scroll
    );
    passwordLineEdit->setObjectName(QStringLiteral("passwordLineEdit"));
    addCardRow(credentialLayout, QStringLiteral("密码"), QString(), passwordField);

    QWidget *totpField = makeSecretField(
        totpSecretLineEdit,
        totpRevealButton,
        QStringLiteral("Base32 密钥（留空手动输入）"),
        scroll
    );
    totpSecretLineEdit->setObjectName(QStringLiteral("totpSecretLineEdit"));
    addCardRow(
        credentialLayout,
        QStringLiteral("TOTP 动态密钥"),
        QStringLiteral("填写后登录时自动生成动态验证码"),
        totpField
    );

    credentialsAsArgumentsSwitch = new ToggleSwitch;
    credentialsAsArgumentsSwitch->setObjectName(QStringLiteral("credentialsAsArgumentsSwitch"));
    addCardRow(
        credentialLayout,
        QStringLiteral("凭据以命令行参数传递"),
        QStringLiteral("默认通过环境变量传递，更安全；仅兼容特殊核心时开启"),
        credentialsAsArgumentsSwitch
    );

    // 4. Web SSO auto-login
    QVBoxLayout *ssoLayout = nullptr;
    ssoAutoLoginCard = addCardSection(
        pageLayout,
        QStringLiteral("Web SSO 自动登录（CAS / OAuth2）"),
        ssoLayout,
        scroll
    );

    ssoAutoLoginSwitch = new ToggleSwitch;
    ssoAutoLoginSwitch->setObjectName(QStringLiteral("ssoAutoLoginSwitch"));
    addCardRow(
        ssoLayout,
        QStringLiteral("自动填充并登录"),
        QStringLiteral("记住账号密码并在单点登录页面自动提交认证"),
        ssoAutoLoginSwitch,
        false
    );

    ssoSilentAutoLoginSwitch = new ToggleSwitch;
    ssoSilentAutoLoginSwitch->setObjectName(QStringLiteral("ssoSilentAutoLoginSwitch"));
    addCardRow(
        ssoLayout,
        QStringLiteral("后台静默认证"),
        QStringLiteral("隐藏 SSO 窗口在后台自动完成认证，遇到验证码时再自动弹出"),
        ssoSilentAutoLoginSwitch
    );

    // 5. EasyConnect client certificate
    QVBoxLayout *certLayout = nullptr;
    certCard = addCardSection(
        pageLayout,
        QStringLiteral("客户端证书（EasyConnect）"),
        certLayout,
        scroll
    );

    auto *certBrowseWidget = new QWidget;
    auto *certBrowseLayout = new QHBoxLayout(certBrowseWidget);
    certBrowseLayout->setContentsMargins(0, 0, 0, 0);
    certBrowseLayout->setSpacing(6);
    certFileLineEdit = new QLineEdit(certBrowseWidget);
    certFileLineEdit->setObjectName(QStringLiteral("certFileLineEdit"));
    certFileLineEdit->setPlaceholderText(QStringLiteral("P12 / PFX 证书路径"));
    certFileBrowseButton = makeSecondaryButton(QStringLiteral("浏览..."), certBrowseWidget);
    certBrowseLayout->addWidget(certFileLineEdit, 1);
    certBrowseLayout->addWidget(certFileBrowseButton, 0);
    connect(certFileBrowseButton, &QPushButton::clicked, this, [this]()
    {
        const QString filename = QFileDialog::getOpenFileName(
            this,
            QStringLiteral("选择证书文件"),
            QStandardPaths::writableLocation(QStandardPaths::HomeLocation),
            QStringLiteral("P12 Certificate(*.p12 *.pfx);;All Files(*.*)")
        );
        if (!filename.isEmpty())
        {
            certFileLineEdit->setText(filename);
        }
    });
    addCardRow(certLayout, QStringLiteral("证书文件"), QString(), certBrowseWidget, false, StandardFieldWidth);

    QWidget *certPasswordField = makeSecretField(
        certPasswordLineEdit,
        certPasswordRevealButton,
        QStringLiteral("证书密码"),
        scroll
    );
    certPasswordLineEdit->setObjectName(QStringLiteral("certPasswordLineEdit"));
    addCardRow(certLayout, QStringLiteral("证书密码"), QString(), certPasswordField);

    pageLayout->addStretch(1);
    return scroll;
}

QWidget *SettingWindow::createNetworkPage()
{
    QVBoxLayout *pageLayout = nullptr;
    QWidget *scroll = createScrollablePage(pageStack, pageLayout);

    // 1. Server & DNS
    QVBoxLayout *serverLayout = nullptr;
    addCardSection(pageLayout, QStringLiteral("服务器与 DNS"), serverLayout, scroll);

    serverAddressLineEdit = new QLineEdit;
    serverAddressLineEdit->setObjectName(QStringLiteral("serverAddressLineEdit"));
    serverAddressLineEdit->setPlaceholderText(QStringLiteral("vpn.example.edu.cn"));
    addCardRow(
        serverLayout,
        QStringLiteral("服务器地址"),
        QStringLiteral("VPN 网关域名或 IP 地址"),
        serverAddressLineEdit,
        false,
        StandardFieldWidth
    );

    serverPortSpinBox = new QSpinBox;
    serverPortSpinBox->setObjectName(QStringLiteral("serverPortSpinBox"));
    serverPortSpinBox->setRange(1, 65535);
    configureSpinBox(serverPortSpinBox, StandardSpinBoxWidth, wheelFilter);
    addCardRow(serverLayout, QStringLiteral("服务器端口"), QString(), serverPortSpinBox);

    dnsAutoSwitch = new ToggleSwitch;
    dnsAutoSwitch->setObjectName(QStringLiteral("dnsAutoSwitch"));
    addCardRow(
        serverLayout,
        QStringLiteral("自动获取服务端 DNS"),
        QStringLiteral("关闭后可手动指定主 DNS 服务器"),
        dnsAutoSwitch
    );

    dnsLineEdit = new QLineEdit;
    dnsLineEdit->setObjectName(QStringLiteral("dnsLineEdit"));
    dnsLineEdit->setPlaceholderText(QStringLiteral("自动获取时无需填写"));
    connect(dnsAutoSwitch, &QAbstractButton::toggled, dnsLineEdit, &QWidget::setDisabled);
    addCardRow(serverLayout, QStringLiteral("主 DNS"), QString(), dnsLineEdit, true, StandardFieldWidth);

    secondaryDnsLineEdit = new QLineEdit;
    secondaryDnsLineEdit->setObjectName(QStringLiteral("secondaryDnsLineEdit"));
    secondaryDnsLineEdit->setPlaceholderText(QStringLiteral("如 1.1.1.1（留空）"));
    addCardRow(serverLayout, QStringLiteral("备用 DNS"), QString(), secondaryDnsLineEdit, true, StandardFieldWidth);

    localDnsServerLineEdit = new QLineEdit;
    localDnsServerLineEdit->setObjectName(QStringLiteral("localDnsServerLineEdit"));
    localDnsServerLineEdit->setPlaceholderText(QStringLiteral("留空自动"));
    addCardRow(
        serverLayout,
        QStringLiteral("本地 DNS 服务器"),
        QStringLiteral("用于解析 VPN 网关域名的本地 DNS"),
        localDnsServerLineEdit,
        true,
        StandardFieldWidth
    );

    dnsServerBindLineEdit = new QLineEdit;
    dnsServerBindLineEdit->setObjectName(QStringLiteral("dnsServerBindLineEdit"));
    dnsServerBindLineEdit->setPlaceholderText(QStringLiteral("如 127.0.0.1:5353"));
    addCardRow(
        serverLayout,
        QStringLiteral("本地 DNS 监听地址"),
        QStringLiteral("本地暴露 VPN DNS 查询端口，留空不启用"),
        dnsServerBindLineEdit,
        true,
        StandardFieldWidth
    );

    dnsTTLSpinBox = new QSpinBox;
    dnsTTLSpinBox->setObjectName(QStringLiteral("dnsTTLSpinBox"));
    dnsTTLSpinBox->setRange(0, 86400);
    configureSpinBox(dnsTTLSpinBox, StandardSpinBoxWidth, wheelFilter);
    addCardRow(
        serverLayout,
        QStringLiteral("DNS 缓存 TTL"),
        QString(),
        wrapSpinBoxWithUnit(dnsTTLSpinBox, QStringLiteral("秒"))
    );

    // 2. Local Proxy & KeepAlive
    QVBoxLayout *proxyLayout = nullptr;
    addCardSection(pageLayout, QStringLiteral("本地代理与定时保活"), proxyLayout, scroll);

    socks5PortSpinBox = new QSpinBox;
    socks5PortSpinBox->setObjectName(QStringLiteral("socks5PortSpinBox"));
    socks5PortSpinBox->setRange(0, 65535);
    configureSpinBox(socks5PortSpinBox, StandardSpinBoxWidth, wheelFilter);
    addCardRow(
        proxyLayout,
        QStringLiteral("SOCKS5 代理端口"),
        QStringLiteral("内置虚拟测活域名 http://xtrust.health.invalid/，可供 Surge 等工具 0 流量测活"),
        socks5PortSpinBox,
        false
    );

    httpPortSpinBox = new QSpinBox;
    httpPortSpinBox->setObjectName(QStringLiteral("httpPortSpinBox"));
    httpPortSpinBox->setRange(0, 65535);
    configureSpinBox(httpPortSpinBox, StandardSpinBoxWidth, wheelFilter);
    addCardRow(proxyLayout, QStringLiteral("HTTP 代理端口"), QString(), httpPortSpinBox);

    outsideAccessSwitch = new ToggleSwitch;
    outsideAccessSwitch->setObjectName(QStringLiteral("outsideAccessSwitch"));
    addCardRow(
        proxyLayout,
        QStringLiteral("允许局域网访问"),
        QStringLiteral("将 SOCKS5 / HTTP 监听地址绑定至 [::]"),
        outsideAccessSwitch
    );

    keepAliveSwitch = new ToggleSwitch;
    keepAliveSwitch->setObjectName(QStringLiteral("keepAliveSwitch"));
    addCardRow(
        proxyLayout,
        QStringLiteral("定时保活"),
        QStringLiteral("每 60 秒向隧道内发送心跳或请求保活 URL，防止服务端空闲踢下线"),
        keepAliveSwitch
    );

    keepAliveUrlLineEdit = new QLineEdit;
    keepAliveUrlLineEdit->setObjectName(QStringLiteral("keepAliveUrlLineEdit"));
    keepAliveUrlLineEdit->setPlaceholderText(QStringLiteral("留空使用默认保活"));
    keepAliveUrlLineEdit->setToolTip(
        QStringLiteral("填写校园内网轻量可达地址（如 http://10.x.x.x:port/），请勿填 xtrust.health.invalid")
    );
    connect(keepAliveSwitch, &QAbstractButton::toggled,
            keepAliveUrlLineEdit, &QWidget::setEnabled);
    addCardRow(
        proxyLayout,
        QStringLiteral("定时保活 URL"),
        QStringLiteral("建议填写校内轻量可达地址，请勿填写虚拟测活域名"),
        keepAliveUrlLineEdit,
        true,
        StandardFieldWidth
    );

    multiLineSwitch = new ToggleSwitch;
    multiLineSwitch->setObjectName(QStringLiteral("multiLineSwitch"));
    addCardRow(
        proxyLayout,
        QStringLiteral("自动选择最优线路"),
        QStringLiteral("周期性测速并切换延迟最低的 VPN 节点"),
        multiLineSwitch
    );

    updateBestNodesIntervalSpinBox = new QSpinBox;
    updateBestNodesIntervalSpinBox->setObjectName(QStringLiteral("updateBestNodesIntervalSpinBox"));
    updateBestNodesIntervalSpinBox->setRange(0, 2147483647);
    configureSpinBox(updateBestNodesIntervalSpinBox, StandardSpinBoxWidth, wheelFilter);
    connect(multiLineSwitch, &QAbstractButton::toggled,
            updateBestNodesIntervalSpinBox, &QWidget::setEnabled);
    addCardRow(
        proxyLayout,
        QStringLiteral("最佳节点测速间隔"),
        QString(),
        wrapSpinBoxWithUnit(updateBestNodesIntervalSpinBox, QStringLiteral("秒"))
    );

    shadowsocksUrlLineEdit = new QLineEdit;
    shadowsocksUrlLineEdit->setObjectName(QStringLiteral("shadowsocksUrlLineEdit"));
    shadowsocksUrlLineEdit->setPlaceholderText(QStringLiteral("ss://...（留空不启用）"));
    addCardRow(
        proxyLayout,
        QStringLiteral("Shadowsocks URL"),
        QStringLiteral("通过内置 Shadowsocks 转发流量"),
        shadowsocksUrlLineEdit,
        true,
        StandardFieldWidth
    );

    dialDirectProxyLineEdit = new QLineEdit;
    dialDirectProxyLineEdit->setObjectName(QStringLiteral("dialDirectProxyLineEdit"));
    dialDirectProxyLineEdit->setPlaceholderText(QStringLiteral("socks://... 或 http://..."));
    addCardRow(
        proxyLayout,
        QStringLiteral("直连前置代理"),
        QStringLiteral("直连流量转发至前置代理"),
        dialDirectProxyLineEdit,
        true,
        StandardFieldWidth
    );

    bindInterfaceLineEdit = new QLineEdit;
    bindInterfaceLineEdit->setObjectName(QStringLiteral("bindInterfaceLineEdit"));
    bindInterfaceLineEdit->setPlaceholderText(QStringLiteral("留空自动选择"));
    addCardRow(
        proxyLayout,
        QStringLiteral("绑定网络接口"),
        QStringLiteral("指定底层出口物理网卡"),
        bindInterfaceLineEdit,
        true,
        StandardFieldWidth
    );

    autoDetectInterfaceSwitch = new ToggleSwitch;
    autoDetectInterfaceSwitch->setObjectName(QStringLiteral("autoDetectInterfaceSwitch"));
    addCardRow(
        proxyLayout,
        QStringLiteral("自动检测底层网口"),
        QStringLiteral("避免 TUN 或虚拟网卡造成的回环路由"),
        autoDetectInterfaceSwitch
    );

    // 3. Tunnel & Advanced routing
    QVBoxLayout *tunnelLayout = nullptr;
    addCardSection(pageLayout, QStringLiteral("隧道与高级路由"), tunnelLayout, scroll);

    tunSwitch = new ToggleSwitch;
    tunSwitch->setObjectName(QStringLiteral("tunSwitch"));
    addCardRow(
        tunnelLayout,
        QStringLiteral("TUN 虚拟网卡模式"),
        QStringLiteral("开启全局/路由级透明代理（通常需要管理员权限）"),
        tunSwitch,
        false
    );

    routeSwitch = new ToggleSwitch;
    routeSwitch->setObjectName(QStringLiteral("routeSwitch"));
    addCardRow(tunnelLayout, QStringLiteral("自动设置系统路由（TUN）"), QString(), routeSwitch);

    dnsHijackSwitch = new ToggleSwitch;
    dnsHijackSwitch->setObjectName(QStringLiteral("dnsHijackSwitch"));
    addCardRow(tunnelLayout, QStringLiteral("DNS 劫持（TUN）"), QString(), dnsHijackSwitch);

    fakeIPSwitch = new ToggleSwitch;
    fakeIPSwitch->setObjectName(QStringLiteral("fakeIPSwitch"));
    addCardRow(
        tunnelLayout,
        QStringLiteral("Fake IP（TUN）"),
        QStringLiteral("仅 aTrust 协议 TUN 模式下生效"),
        fakeIPSwitch
    );

    connect(tunSwitch, &QAbstractButton::toggled, this, [this](bool enabled)
    {
        routeSwitch->setEnabled(enabled);
        dnsHijackSwitch->setEnabled(enabled);
        fakeIPSwitch->setEnabled(enabled);
    });

    tcpTunnelModeSwitch = new ToggleSwitch;
    tcpTunnelModeSwitch->setObjectName(QStringLiteral("tcpTunnelModeSwitch"));
    addCardRow(
        tunnelLayout,
        QStringLiteral("禁用 L3 隧道"),
        QStringLiteral("仅使用 TCP 代理转发（不使用三层隧道）"),
        tcpTunnelModeSwitch
    );

    proxyAllSwitch = new ToggleSwitch;
    proxyAllSwitch->setObjectName(QStringLiteral("proxyAllSwitch"));
    addCardRow(
        tunnelLayout,
        QStringLiteral("代理全部流量"),
        QStringLiteral("将所有流量经 VPN 隧道转发"),
        proxyAllSwitch
    );

    skipDomainResourceSwitch = new ToggleSwitch;
    skipDomainResourceSwitch->setObjectName(QStringLiteral("skipDomainResourceSwitch"));
    addCardRow(tunnelLayout, QStringLiteral("忽略下发域名资源"), QString(), skipDomainResourceSwitch);

    disableServerConfigSwitch = new ToggleSwitch;
    disableServerConfigSwitch->setObjectName(QStringLiteral("disableServerConfigSwitch"));
    addCardRow(tunnelLayout, QStringLiteral("忽略服务器推送配置"), QString(), disableServerConfigSwitch);

    disableDNSSwitch = new ToggleSwitch;
    disableDNSSwitch->setObjectName(QStringLiteral("disableDNSSwitch"));
    addCardRow(tunnelLayout, QStringLiteral("禁用内部 DNS"), QString(), disableDNSSwitch);

    zjuDefaultSwitch = new ToggleSwitch;
    zjuDefaultSwitch->setObjectName(QStringLiteral("zjuDefaultSwitch"));
    addCardRow(tunnelLayout, QStringLiteral("ZJU 默认配置"), QString(), zjuDefaultSwitch);

    portForwardingPushButton = makeSecondaryButton(QStringLiteral("配置..."));
    connect(portForwardingPushButton, &QPushButton::clicked, this, [this]()
    {
        if (extraSettingWindow != nullptr)
        {
            extraSettingWindow->close();
        }
        extraSettingWindow = new ExtraSettingWindow(this);
        extraSettingWindow->setup(
            tcpPortForwarding,
            udpPortForwarding,
            customDNS,
            customProxyDomain,
            extraArguments
        );
        connect(extraSettingWindow, &ExtraSettingWindow::applied, this,
                [this](
                    const QString &tcpForwarding,
                    const QString &udpForwarding,
                    const QString &customDnsValue,
                    const QString &customProxyDomainValue,
                    const QString &extraArg)
                {
                    tcpPortForwarding = tcpForwarding;
                    udpPortForwarding = udpForwarding;
                    customDNS = customDnsValue;
                    customProxyDomain = customProxyDomainValue;
                    extraArguments = extraArg;
                });
        extraSettingWindow->show();
    });
    addCardRow(
        tunnelLayout,
        QStringLiteral("端口转发、自定义 Hosts 与附加参数"),
        QStringLiteral("配置本地 TCP/UDP 转发规则、自定义分流域名及 CLI 参数"),
        portForwardingPushButton
    );

    pageLayout->addStretch(1);
    return scroll;
}

QWidget *SettingWindow::createDebugPage()
{
    QVBoxLayout *pageLayout = nullptr;
    QWidget *scroll = createScrollablePage(pageStack, pageLayout);

    QVBoxLayout *debugLayout = nullptr;
    addCardSection(pageLayout, QStringLiteral("调试输出"), debugLayout, scroll);

    detailedDebugSwitch = new ToggleSwitch;
    detailedDebugSwitch->setObjectName(QStringLiteral("detailedDebugSwitch"));
    addCardRow(
        debugLayout,
        QStringLiteral("开启详细调试日志"),
        QStringLiteral("向日志记录详细的协议握手与网络诊断信息"),
        detailedDebugSwitch,
        false
    );

    debugPcapSwitch = new ToggleSwitch;
    debugPcapSwitch->setObjectName(QStringLiteral("debugPcapSwitch"));
    addCardRow(
        debugLayout,
        QStringLiteral("导出调试抓包（PCAP）"),
        QStringLiteral("在日志目录保存虚拟网卡/隧道抓包文件"),
        debugPcapSwitch
    );

    debugTlsLogSwitch = new ToggleSwitch;
    debugTlsLogSwitch->setObjectName(QStringLiteral("debugTlsLogSwitch"));
    addCardRow(
        debugLayout,
        QStringLiteral("导出 TLS 会话密钥日志（SSLKEYLOG）"),
        QStringLiteral("供 Wireshark 配合抓包解密调试分析"),
        debugTlsLogSwitch
    );

    openLogDirectoryPushButton = makeSecondaryButton(QStringLiteral("打开目录..."));
    connect(openLogDirectoryPushButton, &QPushButton::clicked, this, [this]()
    {
        if (!QDesktopServices::openUrl(
                QUrl::fromLocalFile(ApplicationPaths::logDirectory())))
        {
            QMessageBox::warning(this, QStringLiteral("日志目录"), QStringLiteral("无法打开日志目录。"));
        }
    });
    addCardRow(
        debugLayout,
        QStringLiteral("日志与抓包目录"),
        QStringLiteral("复现问题后可进入该目录打包最新日志用于排查"),
        openLogDirectoryPushButton
    );

    // Amber security banner
    auto *warningBanner = new QFrame(scroll);
    warningBanner->setObjectName(QStringLiteral("debugWarningBanner"));
    auto *warningLayout = new QVBoxLayout(warningBanner);
    warningLayout->setContentsMargins(16, 12, 16, 12);
    warningLayout->setSpacing(4);

    auto *warningTitle = new QLabel(QStringLiteral("安全提示"), warningBanner);
    warningTitle->setObjectName(QStringLiteral("debugWarningTitleLabel"));
    warningLayout->addWidget(warningTitle);

    auto *warningBody = new QLabel(
        QStringLiteral("调试日志、PCAP 抓包与 TLS 会话密钥可能包含账号、访问地址及会话密钥等敏感信息，请勿随意发送给他人。"),
        warningBanner
    );
    warningBody->setObjectName(QStringLiteral("debugWarningBodyLabel"));
    warningBody->setWordWrap(true);
    warningLayout->addWidget(warningBody);

    pageLayout->addWidget(warningBanner);
    pageLayout->addStretch(1);
    return scroll;
}

void SettingWindow::applyColorScheme(Qt::ColorScheme scheme)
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

void SettingWindow::setCurrentTab(int index)
{
    if (index < 0 || index >= segmentButtons.size() || pageStack == nullptr)
    {
        return;
    }
    if (!hasProfileSettings && index > 0)
    {
        index = 0;
    }
    segmentButtons.at(index)->setChecked(true);
    pageStack->setCurrentIndex(index);
}

QString SettingWindow::targetProfileId() const
{
    return profileId;
}

QString SettingWindow::selectedProtocol() const
{
    return (atrustSegmentButton != nullptr && atrustSegmentButton->isChecked())
        ? QStringLiteral("atrust")
        : QStringLiteral("easyconnect");
}

QString SettingWindow::selectedAuthType() const
{
    if (authTypeComboBox == nullptr)
    {
        return QStringLiteral("psw");
    }
    return authTypeComboBox->currentData().toString();
}

void SettingWindow::updateProtocolControls()
{
    const bool isAtrust = atrustSegmentButton != nullptr && atrustSegmentButton->isChecked();
    if (atrustAuthCard != nullptr)
    {
        atrustAuthCard->setEnabled(isAtrust);
    }
    if (certCard != nullptr)
    {
        certCard->setEnabled(!isAtrust);
    }
    updateManualAuthControls();
    updateSsoAutoLoginControls();
}

void SettingWindow::updateManualAuthControls()
{
    const bool isAtrust = atrustSegmentButton != nullptr && atrustSegmentButton->isChecked();
    const bool manual = manualConfigSwitch != nullptr && manualConfigSwitch->isChecked();
    const bool allowManualFields = isAtrust && manual;

    if (authTypeComboBox != nullptr)
    {
        authTypeComboBox->setEnabled(allowManualFields);
    }
    if (loginDomainLineEdit != nullptr)
    {
        loginDomainLineEdit->setEnabled(allowManualFields);
    }
    if (loginUrlLineEdit != nullptr)
    {
        loginUrlLineEdit->setEnabled(allowManualFields);
    }

    const bool smsSelected = isAtrust && selectedAuthType() == QLatin1String("smsCheckCode");
    if (countryCodeLineEdit != nullptr)
    {
        countryCodeLineEdit->setEnabled(smsSelected);
    }
    if (phoneNumberLineEdit != nullptr)
    {
        phoneNumberLineEdit->setEnabled(smsSelected);
    }
}

void SettingWindow::updateSsoAutoLoginControls()
{
    const bool isAtrust = atrustSegmentButton != nullptr && atrustSegmentButton->isChecked();
    const QString authType = selectedAuthType();
    const bool webSso =
        isAtrust && (authType == QLatin1String("cas") || authType == QLatin1String("httpsOauth2"));
    if (ssoAutoLoginCard != nullptr)
    {
        ssoAutoLoginCard->setEnabled(webSso);
    }
    if (ssoAutoLoginSwitch != nullptr)
    {
        ssoAutoLoginSwitch->setEnabled(webSso);
    }
    if (ssoSilentAutoLoginSwitch != nullptr)
    {
        ssoSilentAutoLoginSwitch->setEnabled(webSso);
    }
}

bool SettingWindow::shouldCheckCredential() const
{
    if (!hasProfileSettings)
    {
        return false;
    }
    if (selectedProtocol() == QLatin1String("atrust"))
    {
        return selectedAuthType() == QLatin1String("psw");
    }
    return certFileLineEdit != nullptr && !certFileLineEdit->text().isEmpty();
}

void SettingWindow::loadSettings()
{
    const ProfileManager profileManager;
    autoStartSwitch->setChecked(profileManager.autoStartEnabled());
    silentStartSwitch->setChecked(profileManager.silentStartEnabled());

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

    if (settings == nullptr)
    {
        return;
    }

    configVersionLabel->setText(
        QStringLiteral("当前 %1  ·  程序 %2")
            .arg(settings->value("Common/ConfigVersion").toInt())
            .arg(ApplicationConstants::ConfigVersion)
    );

    connectAfterStartSwitch->setChecked(settings->value("Common/ConnectAfterStart").toBool());
    checkUpdateAfterStartSwitch->setChecked(
        settings->value("Common/CheckUpdateAfterStart").toBool()
    );
    autoSetProxySwitch->setChecked(settings->value("Common/AutoSetProxy").toBool());
    suppressProxyOverrideWarningSwitch->setChecked(
        settings->value("Common/SuppressProxyOverrideWarning", false).toBool()
    );
    const bool autoReconnect = settings->value("Common/AutoReconnect").toBool();
    autoReconnectSwitch->setChecked(autoReconnect);
    reconnectTimeSpinBox->setValue(
        qMax(1, settings->value("Common/ReconnectTime", 1).toInt())
    );
    reconnectTimeSpinBox->setEnabled(autoReconnect);
    systemProxyBypassLineEdit->setText(settings->value("Common/SystemProxyBypass").toString());

    // Auth & credentials
    if (settings->value("ZJUConnect/Protocol").toString() == QLatin1String("atrust"))
    {
        atrustSegmentButton->setChecked(true);
    }
    else
    {
        easyconnectSegmentButton->setChecked(true);
    }

    const QString authType = settings->value("ZJUConnect/AuthType").toString();
    int authIdx = authTypeComboBox->findData(authType);
    if (authIdx < 0)
    {
        authIdx = 0;
    }
    authTypeComboBox->setCurrentIndex(authIdx);

    loginDomainLineEdit->setText(settings->value("ZJUConnect/LoginDomain").toString());
    loginUrlLineEdit->setText(settings->value("ZJUConnect/LoginURL").toString());
    countryCodeLineEdit->setText(settings->value("ZJUConnect/PhoneCountryCode").toString());
    phoneNumberLineEdit->setText(settings->value("ZJUConnect/PhoneNumber").toString());

    usernameLineEdit->setText(settings->value("Credential/Username").toString());
    passwordLineEdit->setText(
        QByteArray::fromBase64(settings->value("Credential/Password").toString().toUtf8())
    );
    totpSecretLineEdit->setText(settings->value("Credential/TOTPSecret").toString());
    credentialsAsArgumentsSwitch->setChecked(
        settings->value("ZJUConnect/CredentialsAsArguments", false).toBool()
    );

    ssoAutoLoginSwitch->setChecked(settings->value("ZJUConnect/SsoAutoLogin", false).toBool());
    ssoSilentAutoLoginSwitch->setChecked(
        settings->value("ZJUConnect/SsoSilentAutoLogin", true).toBool()
    );

    certFileLineEdit->setText(settings->value("Credential/CertFile").toString());
    certPasswordLineEdit->setText(
        QByteArray::fromBase64(settings->value("Credential/CertPassword").toString().toUtf8())
    );

    updateProtocolControls();

    // Network & Tunnel
    serverAddressLineEdit->setText(settings->value("ZJUConnect/ServerAddress").toString());
    serverPortSpinBox->setValue(settings->value("ZJUConnect/ServerPort").toInt());

    const bool dnsAuto = settings->value("ZJUConnect/DNSAuto").toBool();
    dnsAutoSwitch->setChecked(dnsAuto);
    dnsLineEdit->setText(settings->value("ZJUConnect/DNS").toString());
    dnsLineEdit->setDisabled(dnsAuto);

    secondaryDnsLineEdit->setText(settings->value("ZJUConnect/SecondaryDNS").toString());
    localDnsServerLineEdit->setText(
        settings->value("ZJUConnect/LocalDNSServer", "").toString()
    );
    dnsServerBindLineEdit->setText(
        settings->value("ZJUConnect/DNSServerBind", "").toString()
    );
    dnsTTLSpinBox->setValue(settings->value("ZJUConnect/DNSTTL").toInt());

    socks5PortSpinBox->setValue(settings->value("ZJUConnect/SOCKS5Port").toInt());
    httpPortSpinBox->setValue(settings->value("ZJUConnect/HTTPPort").toInt());
    outsideAccessSwitch->setChecked(settings->value("ZJUConnect/OutsideAccess").toBool());

    const bool keepAliveEnabled = settings->value("ZJUConnect/KeepAlive").toBool();
    keepAliveSwitch->setChecked(keepAliveEnabled);
    keepAliveUrlLineEdit->setText(settings->value("ZJUConnect/KeepAliveURL", "").toString());
    keepAliveUrlLineEdit->setEnabled(keepAliveEnabled);

    const bool multiLineEnabled = settings->value("ZJUConnect/MultiLine").toBool();
    multiLineSwitch->setChecked(multiLineEnabled);
    updateBestNodesIntervalSpinBox->setValue(
        settings->value("ZJUConnect/UpdateBestNodesInterval", 300).toInt()
    );
    updateBestNodesIntervalSpinBox->setEnabled(multiLineEnabled);
    shadowsocksUrlLineEdit->setText(settings->value("ZJUConnect/ShadowsocksURL").toString());
    dialDirectProxyLineEdit->setText(settings->value("ZJUConnect/DialDirectProxy").toString());
    bindInterfaceLineEdit->setText(settings->value("ZJUConnect/BindInterface", "").toString());
    autoDetectInterfaceSwitch->setChecked(
        settings->value("ZJUConnect/AutoDetectInterface", false).toBool()
    );

    const bool tunEnabled = settings->value("ZJUConnect/TUNMode").toBool();
    tunSwitch->setChecked(tunEnabled);
    routeSwitch->setChecked(settings->value("ZJUConnect/AddRoute").toBool());
    dnsHijackSwitch->setChecked(settings->value("ZJUConnect/DNSHijack").toBool());
    fakeIPSwitch->setChecked(settings->value("ZJUConnect/FakeIP").toBool());
    routeSwitch->setEnabled(tunEnabled);
    dnsHijackSwitch->setEnabled(tunEnabled);
    fakeIPSwitch->setEnabled(tunEnabled);

    tcpTunnelModeSwitch->setChecked(settings->value("ZJUConnect/TCPTunnelMode").toBool());
    proxyAllSwitch->setChecked(settings->value("ZJUConnect/ProxyAll").toBool());
    skipDomainResourceSwitch->setChecked(
        settings->value("ZJUConnect/SkipDomainResource").toBool()
    );
    disableServerConfigSwitch->setChecked(
        settings->value("ZJUConnect/DisableServerConfig").toBool()
    );
    disableDNSSwitch->setChecked(settings->value("ZJUConnect/DisableZJUDNS").toBool());
    zjuDefaultSwitch->setChecked(settings->value("ZJUConnect/ZJUDefault").toBool());

    tcpPortForwarding = settings->value("ZJUConnect/TCPPortForwarding").toString();
    udpPortForwarding = settings->value("ZJUConnect/UDPPortForwarding").toString();
    customDNS = settings->value("ZJUConnect/CustomDNS").toString();
    customProxyDomain = settings->value("ZJUConnect/CustomProxyDomain").toString();
    extraArguments = settings->value("ZJUConnect/ExtraArguments").toString();

    // Debug
    detailedDebugSwitch->setChecked(settings->value("ZJUConnect/Debug").toBool());
    debugPcapSwitch->setChecked(settings->value("ZJUConnect/DebugPCAP", false).toBool());
    debugTlsLogSwitch->setChecked(settings->value("ZJUConnect/DebugTLSLog", false).toBool());
}

void SettingWindow::applySettings()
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

    if (settings == nullptr)
    {
        return;
    }

    settings->setValue("Credential/Username", usernameLineEdit->text());
    settings->setValue(
        "Credential/Password",
        QString(passwordLineEdit->text().toUtf8().toBase64())
    );
    settings->setValue("Credential/TOTPSecret", totpSecretLineEdit->text());
    settings->setValue("Credential/CertFile", certFileLineEdit->text());
    settings->setValue(
        "Credential/CertPassword",
        QString(certPasswordLineEdit->text().toUtf8().toBase64())
    );
    settings->setValue(
        "ZJUConnect/CredentialsAsArguments",
        credentialsAsArgumentsSwitch->isChecked()
    );

    settings->setValue("Common/ConnectAfterStart", connectAfterStartSwitch->isChecked());
    settings->setValue(
        "Common/CheckUpdateAfterStart",
        checkUpdateAfterStartSwitch->isChecked()
    );
    settings->setValue("Common/AutoSetProxy", autoSetProxySwitch->isChecked());
    settings->setValue("Common/ReconnectTime", reconnectTimeSpinBox->value());
    settings->setValue("Common/AutoReconnect", autoReconnectSwitch->isChecked());
    settings->setValue("Common/SystemProxyBypass", systemProxyBypassLineEdit->text());
    settings->setValue(
        "Common/SuppressProxyOverrideWarning",
        suppressProxyOverrideWarningSwitch->isChecked()
    );

    settings->setValue("ZJUConnect/ServerAddress", serverAddressLineEdit->text());
    settings->setValue("ZJUConnect/ServerPort", serverPortSpinBox->value());
    settings->setValue("ZJUConnect/DNS", dnsLineEdit->text());
    settings->setValue("ZJUConnect/DNSAuto", dnsAutoSwitch->isChecked());
    settings->setValue("ZJUConnect/SecondaryDNS", secondaryDnsLineEdit->text());
    settings->setValue(
        "ZJUConnect/LocalDNSServer",
        localDnsServerLineEdit->text().trimmed()
    );
    settings->setValue(
        "ZJUConnect/DNSServerBind",
        dnsServerBindLineEdit->text().trimmed()
    );
    settings->setValue("ZJUConnect/DNSTTL", dnsTTLSpinBox->value());
    settings->setValue("ZJUConnect/SOCKS5Port", socks5PortSpinBox->value());
    settings->setValue("ZJUConnect/HTTPPort", httpPortSpinBox->value());
    settings->setValue("ZJUConnect/ShadowsocksURL", shadowsocksUrlLineEdit->text());
    settings->setValue("ZJUConnect/DialDirectProxy", dialDirectProxyLineEdit->text());
    settings->setValue(
        "ZJUConnect/UpdateBestNodesInterval",
        updateBestNodesIntervalSpinBox->value()
    );

    settings->setValue("ZJUConnect/Protocol", selectedProtocol());
    settings->setValue(
        "ZJUConnect/EasyConnectAuthType",
        certFileLineEdit->text().isEmpty() ? "password" : "certificate"
    );
    settings->setValue("ZJUConnect/LoginDomain", loginDomainLineEdit->text());
    settings->setValue("ZJUConnect/AuthType", selectedAuthType());
    settings->setValue("ZJUConnect/LoginURL", loginUrlLineEdit->text());
    settings->setValue("ZJUConnect/SsoAutoLogin", ssoAutoLoginSwitch->isChecked());
    settings->setValue(
        "ZJUConnect/SsoSilentAutoLogin",
        ssoSilentAutoLoginSwitch->isChecked()
    );
    settings->setValue("ZJUConnect/PhoneCountryCode", countryCodeLineEdit->text());
    settings->setValue("ZJUConnect/PhoneNumber", phoneNumberLineEdit->text());

    settings->setValue("ZJUConnect/MultiLine", multiLineSwitch->isChecked());
    settings->setValue("ZJUConnect/KeepAlive", keepAliveSwitch->isChecked());
    settings->setValue("ZJUConnect/KeepAliveURL", keepAliveUrlLineEdit->text().trimmed());
    settings->setValue("ZJUConnect/BindInterface", bindInterfaceLineEdit->text().trimmed());
    settings->setValue("ZJUConnect/OutsideAccess", outsideAccessSwitch->isChecked());

    settings->setValue("ZJUConnect/SkipDomainResource", skipDomainResourceSwitch->isChecked());
    settings->setValue(
        "ZJUConnect/DisableServerConfig",
        disableServerConfigSwitch->isChecked()
    );
    settings->setValue("ZJUConnect/ProxyAll", proxyAllSwitch->isChecked());

    settings->setValue("ZJUConnect/DisableZJUDNS", disableDNSSwitch->isChecked());
    settings->setValue("ZJUConnect/ZJUDefault", zjuDefaultSwitch->isChecked());
    settings->setValue("ZJUConnect/Debug", detailedDebugSwitch->isChecked());
    settings->setValue("ZJUConnect/DebugPCAP", debugPcapSwitch->isChecked());
    settings->setValue("ZJUConnect/DebugTLSLog", debugTlsLogSwitch->isChecked());

    settings->setValue("ZJUConnect/TUNMode", tunSwitch->isChecked());
    settings->setValue("ZJUConnect/AddRoute", routeSwitch->isChecked());
    settings->setValue("ZJUConnect/DNSHijack", dnsHijackSwitch->isChecked());
    settings->setValue("ZJUConnect/FakeIP", fakeIPSwitch->isChecked());
    settings->setValue("ZJUConnect/TCPTunnelMode", tcpTunnelModeSwitch->isChecked());
    settings->setValue(
        "ZJUConnect/AutoDetectInterface",
        autoDetectInterfaceSwitch->isChecked()
    );

    settings->setValue("ZJUConnect/TCPPortForwarding", tcpPortForwarding);
    settings->setValue("ZJUConnect/UDPPortForwarding", udpPortForwarding);
    settings->setValue("ZJUConnect/CustomDNS", customDNS);
    settings->setValue("ZJUConnect/CustomProxyDomain", customProxyDomain);
    settings->setValue("ZJUConnect/ExtraArguments", extraArguments);

    settings->setValue(
        "Common/ConfigVersion",
        ApplicationConstants::ConfigVersion
    );

    settings->sync();
}

bool SettingWindow::isAuthSettingChanged() const
{
    if (!hasProfileSettings)
    {
        return false;
    }

    const QString previousProtocol =
        settings->value("ZJUConnect/Protocol").toString();
    const bool currentlyAtrust = selectedProtocol() == QLatin1String("atrust");
    if (!currentlyAtrust && previousProtocol != QLatin1String("atrust"))
    {
        return false;
    }
    if (currentlyAtrust && previousProtocol != QLatin1String("atrust"))
    {
        return true;
    }

    const QString currentAuthType = selectedAuthType();
    return currentAuthType != settings->value("ZJUConnect/AuthType").toString()
        || loginDomainLineEdit->text() != settings->value("ZJUConnect/LoginDomain").toString()
        || ((currentAuthType == QLatin1String("cas")
             || currentAuthType == QLatin1String("httpsOauth2"))
            && loginUrlLineEdit->text() != settings->value("ZJUConnect/LoginURL").toString())
        || serverAddressLineEdit->text() != settings->value("ZJUConnect/ServerAddress").toString()
        || serverPortSpinBox->value() != settings->value("ZJUConnect/ServerPort").toInt();
}
