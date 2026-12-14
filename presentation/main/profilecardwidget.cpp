#include "profilecardwidget.h"

#include <QAction>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QResizeEvent>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
QString statePropertyValue(ConnectionState state)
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

QString stateStatusText(ConnectionState state)
{
    switch (state)
    {
    case ConnectionState::Disconnected:
        return QStringLiteral("未连接");
    case ConnectionState::Starting:
        return QStringLiteral("连接中...");
    case ConnectionState::Running:
        return QStringLiteral("已连接");
    case ConnectionState::Degraded:
        return QStringLiteral("连接异常");
    case ConnectionState::Stopping:
        return QStringLiteral("断开中...");
    case ConnectionState::Reconnecting:
        return QStringLiteral("重连中...");
    case ConnectionState::Interrupted:
        return QStringLiteral("已中断");
    case ConnectionState::Failed:
        return QStringLiteral("连接失败");
    }
    return {};
}

bool isSessionActiveState(ConnectionState state)
{
    return state == ConnectionState::Starting
        || state == ConnectionState::Running
        || state == ConnectionState::Degraded
        || state == ConnectionState::Stopping
        || state == ConnectionState::Reconnecting;
}

QString formatPortChip(const QString &prefix, int port)
{
    return port > 0
        ? QStringLiteral("%1 :%2").arg(prefix).arg(port)
        : QStringLiteral("%1 :—").arg(prefix);
}

void repolish(QWidget *widget)
{
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}
}

ProfileCardWidget::ProfileCardWidget(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("profileCard"));
    setFrameShape(QFrame::StyledPanel);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMinimumWidth(0);
    setCursor(Qt::PointingHandCursor);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(12, 12, 12, 12);
    rootLayout->setSpacing(8);

    // Row 1: status dot + profile name + primary pill toggle + more menu
    auto *topRow = new QHBoxLayout();
    topRow->setSpacing(8);

    statusIndicator = new QLabel(this);
    statusIndicator->setObjectName(QStringLiteral("profileCardStatusDot"));
    statusIndicator->setFixedSize(8, 8);

    nameLabel = new QLabel(this);
    nameLabel->setObjectName(QStringLiteral("profileCardNameLabel"));
    nameLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    nameLabel->setMinimumWidth(0);

    actionButton = new QPushButton(QStringLiteral("连接"), this);
    actionButton->setObjectName(QStringLiteral("profileCardActionButton"));
    actionButton->setCursor(Qt::PointingHandCursor);

    moreButton = new QToolButton(this);
    moreButton->setObjectName(QStringLiteral("profileCardMoreButton"));
    moreButton->setText(QStringLiteral("···"));
    moreButton->setToolTip(QStringLiteral("更多操作"));
    moreButton->setPopupMode(QToolButton::InstantPopup);
    moreButton->setCursor(Qt::PointingHandCursor);

    moreMenu = new QMenu(moreButton);
    guideAction = moreMenu->addAction(QStringLiteral("配置引导"));
    systemProxyAction = moreMenu->addAction(QStringLiteral("设为系统代理"));
    moreMenu->addSeparator();
    trustDeviceAction = moreMenu->addAction(QStringLiteral("设置授信设备"));
    untrustDeviceAction = moreMenu->addAction(QStringLiteral("取消授信设备"));
    clearCacheAction = moreMenu->addAction(QStringLiteral("清理登录缓存"));
    moreMenu->addSeparator();
    renameAction = moreMenu->addAction(QStringLiteral("重命名配置"));
    deleteAction = moreMenu->addAction(QStringLiteral("删除配置"));
    moreButton->setMenu(moreMenu);

    topRow->addWidget(statusIndicator, 0, Qt::AlignVCenter);
    topRow->addWidget(nameLabel, 1);
    topRow->addWidget(actionButton, 0, Qt::AlignVCenter);
    topRow->addWidget(moreButton, 0, Qt::AlignVCenter);

    // Row 2: protocol pill + server address + optional mode badges
    auto *middleRow = new QHBoxLayout();
    middleRow->setSpacing(6);

    protocolBadge = new QLabel(this);
    protocolBadge->setObjectName(QStringLiteral("profileProtocolBadge"));

    serverLabel = new QLabel(this);
    serverLabel->setObjectName(QStringLiteral("profileCardServerLabel"));
    serverLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    serverLabel->setMinimumWidth(0);

    autoConnectBadge = new QLabel(QStringLiteral("自连"), this);
    autoConnectBadge->setObjectName(QStringLiteral("profileBadgeLabel"));
    autoConnectBadge->setToolTip(QStringLiteral("启动软件后自动连接此配置"));

    tunBadge = new QLabel(QStringLiteral("TUN"), this);
    tunBadge->setObjectName(QStringLiteral("profileBadgeLabel"));
    tunBadge->setToolTip(QStringLiteral("已启用 TUN 虚拟网卡模式"));

    proxyBadge = new QLabel(QStringLiteral("系统代理"), this);
    proxyBadge->setObjectName(QStringLiteral("profileBadgeAccentLabel"));
    proxyBadge->setToolTip(QStringLiteral("当前全局系统代理指向此配置"));

    middleRow->addWidget(protocolBadge, 0, Qt::AlignVCenter);
    middleRow->addWidget(serverLabel, 1, Qt::AlignVCenter);
    middleRow->addWidget(autoConnectBadge, 0, Qt::AlignVCenter);
    middleRow->addWidget(tunBadge, 0, Qt::AlignVCenter);
    middleRow->addWidget(proxyBadge, 0, Qt::AlignVCenter);

    // Row 3: monospace port chips + status label + ghost settings button
    auto *bottomRow = new QHBoxLayout();
    bottomRow->setSpacing(5);

    socksPortChip = new QLabel(this);
    socksPortChip->setObjectName(QStringLiteral("profilePortChip"));
    socksPortChip->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);

    httpPortChip = new QLabel(this);
    httpPortChip->setObjectName(QStringLiteral("profilePortChip"));
    httpPortChip->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);

    statusLabel = new QLabel(this);
    statusLabel->setObjectName(QStringLiteral("profileCardStatusLabel"));
    statusLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    statusLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    statusLabel->setMinimumWidth(0);

    settingsButton = new QPushButton(QStringLiteral("设置"), this);
    settingsButton->setObjectName(QStringLiteral("profileCardSecondaryButton"));
    settingsButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    settingsButton->setCursor(Qt::PointingHandCursor);

    bottomRow->addWidget(socksPortChip, 0, Qt::AlignVCenter);
    bottomRow->addWidget(httpPortChip, 0, Qt::AlignVCenter);
    bottomRow->addStretch(1);
    bottomRow->addWidget(statusLabel, 0, Qt::AlignVCenter);
    bottomRow->addWidget(settingsButton, 0, Qt::AlignVCenter);

    rootLayout->addLayout(topRow);
    rootLayout->addLayout(middleRow);
    rootLayout->addLayout(bottomRow);

    connect(actionButton, &QPushButton::clicked, this, [this]()
    {
        emit selectedRequested(currentProfileId);
        emit toggleConnectionRequested(currentProfileId);
    });
    connect(settingsButton, &QPushButton::clicked, this, [this]()
    {
        emit selectedRequested(currentProfileId);
        emit openSettingsRequested(currentProfileId);
    });
    connect(guideAction, &QAction::triggered, this, [this]()
    {
        emit openGuideRequested(currentProfileId);
    });
    connect(systemProxyAction, &QAction::triggered, this, [this]()
    {
        emit toggleSystemProxyRequested(currentProfileId);
    });
    connect(trustDeviceAction, &QAction::triggered, this, [this]()
    {
        emit trustDeviceRequested(currentProfileId);
    });
    connect(untrustDeviceAction, &QAction::triggered, this, [this]()
    {
        emit untrustDeviceRequested(currentProfileId);
    });
    connect(clearCacheAction, &QAction::triggered, this, [this]()
    {
        emit clearClientDataRequested(currentProfileId);
    });
    connect(renameAction, &QAction::triggered, this, [this]()
    {
        emit renameRequested(currentProfileId);
    });
    connect(deleteAction, &QAction::triggered, this, [this]()
    {
        emit deleteRequested(currentProfileId);
    });
}

void ProfileCardWidget::setViewModel(const ProfileCardViewModel &viewModel)
{
    currentProfileId = viewModel.profileId;

    const bool active = isSessionActiveState(viewModel.state);
    const QString stateProp = statePropertyValue(viewModel.state);
    const QString selectedProp = viewModel.selected ? QStringLiteral("true") : QStringLiteral("false");

    if (property("selected").toString() != selectedProp)
    {
        setProperty("selected", selectedProp);
        repolish(this);
    }

    const bool statePropChanged = statusIndicator->property("connectionState").toString() != stateProp;
    if (statePropChanged)
    {
        statusIndicator->setProperty("connectionState", stateProp);
        repolish(statusIndicator);
    }

    fullDisplayName = viewModel.displayName;
    nameLabel->setToolTip(fullDisplayName);

    protocolBadge->setText(viewModel.protocolLabel);
    fullServerAddress = viewModel.serverAddress.trimmed().isEmpty()
        ? QStringLiteral("未配置服务器")
        : viewModel.serverAddress.trimmed();
    serverLabel->setToolTip(fullServerAddress);

    autoConnectBadge->setVisible(viewModel.autoConnect);
    tunBadge->setVisible(viewModel.tunEnabled);
    proxyBadge->setVisible(viewModel.systemProxyOwner);

    socksPortChip->setText(formatPortChip(QStringLiteral("SOCKS5"), viewModel.socksPort));
    httpPortChip->setText(formatPortChip(QStringLiteral("HTTP"), viewModel.httpPort));

    statusLabel->setText(stateStatusText(viewModel.state));
    if (statePropChanged)
    {
        statusLabel->setProperty("connectionState", stateProp);
        repolish(statusLabel);
    }

    actionButton->setText(active ? QStringLiteral("断开") : QStringLiteral("连接"));
    if (statePropChanged)
    {
        actionButton->setProperty("connectionState", stateProp);
        repolish(actionButton);
    }

    guideAction->setEnabled(!active);
    systemProxyAction->setEnabled(active && !viewModel.systemProxyBusy);
    systemProxyAction->setText(
        viewModel.systemProxyOwner
            ? QStringLiteral("清除系统代理")
            : QStringLiteral("设为系统代理")
    );
    renameAction->setEnabled(viewModel.canManage && !active);
    deleteAction->setEnabled(viewModel.canManage && !active);

    updateElidedTexts();
    QTimer::singleShot(0, this, &ProfileCardWidget::updateElidedTexts);
}

QString ProfileCardWidget::profileId() const
{
    return currentProfileId;
}

void ProfileCardWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        emit selectedRequested(currentProfileId);
    }
    QFrame::mousePressEvent(event);
}

void ProfileCardWidget::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    updateElidedTexts();
}

void ProfileCardWidget::updateElidedTexts()
{
    if (nameLabel->width() > 8)
    {
        const QFontMetrics nameMetrics(nameLabel->font());
        nameLabel->setText(
            nameMetrics.elidedText(fullDisplayName, Qt::ElideRight, nameLabel->width())
        );
    }
    else
    {
        nameLabel->setText(fullDisplayName);
    }

    if (serverLabel->width() > 8)
    {
        const QFontMetrics serverMetrics(serverLabel->font());
        serverLabel->setText(
            serverMetrics.elidedText(fullServerAddress, Qt::ElideRight, serverLabel->width())
        );
    }
    else
    {
        serverLabel->setText(fullServerAddress);
    }
}
