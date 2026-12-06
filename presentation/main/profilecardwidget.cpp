#include "profilecardwidget.h"

#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QStyle>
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

QString stateStatusText(ConnectionState state, bool systemProxyOwner)
{
    switch (state)
    {
    case ConnectionState::Disconnected:
        return QStringLiteral("尚未连接");
    case ConnectionState::Starting:
        return QStringLiteral("正在连接...");
    case ConnectionState::Running:
        return systemProxyOwner
            ? QStringLiteral("已连接 · 系统代理已启用")
            : QStringLiteral("已连接 · 代理端口运行中");
    case ConnectionState::Stopping:
        return QStringLiteral("正在断开...");
    case ConnectionState::Reconnecting:
        return QStringLiteral("正在重连...");
    case ConnectionState::Interrupted:
        return QStringLiteral("连接已意外断开");
    case ConnectionState::Failed:
        return QStringLiteral("连接失败，请查看右侧日志");
    }
    return {};
}

bool isSessionActiveState(ConnectionState state)
{
    return state == ConnectionState::Starting
        || state == ConnectionState::Running
        || state == ConnectionState::Stopping
        || state == ConnectionState::Reconnecting;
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
    setCursor(Qt::PointingHandCursor);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(12, 10, 12, 10);
    rootLayout->setSpacing(6);

    auto *topRow = new QHBoxLayout();
    topRow->setSpacing(8);

    statusIndicator = new QLabel(this);
    statusIndicator->setObjectName(QStringLiteral("profileCardStatusDot"));
    statusIndicator->setFixedSize(10, 10);

    nameLabel = new QLabel(this);
    nameLabel->setObjectName(QStringLiteral("profileCardNameLabel"));

    autoConnectBadge = new QLabel(QStringLiteral("自连"), this);
    autoConnectBadge->setObjectName(QStringLiteral("profileBadgeLabel"));
    autoConnectBadge->setToolTip(QStringLiteral("启动软件后自动连接此配置"));

    tunBadge = new QLabel(QStringLiteral("TUN"), this);
    tunBadge->setObjectName(QStringLiteral("profileBadgeLabel"));
    tunBadge->setToolTip(QStringLiteral("已启用 TUN 虚拟网卡模式"));

    proxyBadge = new QLabel(QStringLiteral("系统代理"), this);
    proxyBadge->setObjectName(QStringLiteral("profileBadgeAccentLabel"));
    proxyBadge->setToolTip(QStringLiteral("当前全局系统代理指向此配置"));

    actionButton = new QPushButton(QStringLiteral("连接"), this);
    actionButton->setObjectName(QStringLiteral("profileCardActionButton"));
    actionButton->setCursor(Qt::PointingHandCursor);

    settingsButton = new QPushButton(QStringLiteral("设置"), this);
    settingsButton->setObjectName(QStringLiteral("profileCardSecondaryButton"));
    settingsButton->setCursor(Qt::PointingHandCursor);

    moreButton = new QToolButton(this);
    moreButton->setObjectName(QStringLiteral("profileCardMoreButton"));
    moreButton->setText(QStringLiteral("···"));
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

    topRow->addWidget(statusIndicator);
    topRow->addWidget(nameLabel);
    topRow->addWidget(autoConnectBadge);
    topRow->addWidget(tunBadge);
    topRow->addWidget(proxyBadge);
    topRow->addStretch(1);
    topRow->addWidget(actionButton);
    topRow->addWidget(settingsButton);
    topRow->addWidget(moreButton);

    detailLabel = new QLabel(this);
    detailLabel->setObjectName(QStringLiteral("profileCardDetailLabel"));
    detailLabel->setWordWrap(true);

    statusLabel = new QLabel(this);
    statusLabel->setObjectName(QStringLiteral("profileCardStatusLabel"));
    statusLabel->setWordWrap(true);

    rootLayout->addLayout(topRow);
    rootLayout->addWidget(detailLabel);
    rootLayout->addWidget(statusLabel);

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

    setProperty("selected", viewModel.selected ? QStringLiteral("true") : QStringLiteral("false"));
    repolish(this);

    statusIndicator->setProperty("connectionState", stateProp);
    repolish(statusIndicator);

    nameLabel->setText(viewModel.displayName);
    autoConnectBadge->setVisible(viewModel.autoConnect);
    tunBadge->setVisible(viewModel.tunEnabled);
    proxyBadge->setVisible(viewModel.systemProxyOwner);

    QStringList details;
    details.append(viewModel.protocolLabel);
    details.append(
        viewModel.serverAddress.trimmed().isEmpty()
            ? QStringLiteral("未配置服务器")
            : viewModel.serverAddress.trimmed()
    );
    details.append(QStringLiteral("SOCKS5 :%1").arg(viewModel.socksPort));
    details.append(QStringLiteral("HTTP :%1").arg(viewModel.httpPort));
    detailLabel->setText(details.join(QStringLiteral(" · ")));

    statusLabel->setText(stateStatusText(viewModel.state, viewModel.systemProxyOwner));
    statusLabel->setProperty("connectionState", stateProp);
    repolish(statusLabel);

    actionButton->setText(active ? QStringLiteral("断开") : QStringLiteral("连接"));
    actionButton->setProperty("connectionState", stateProp);
    repolish(actionButton);

    guideAction->setEnabled(!active);
    systemProxyAction->setEnabled(active && !viewModel.systemProxyBusy);
    systemProxyAction->setText(
        viewModel.systemProxyOwner
            ? QStringLiteral("清除系统代理")
            : QStringLiteral("设为系统代理")
    );
    renameAction->setEnabled(viewModel.canManage && !active);
    deleteAction->setEnabled(viewModel.canManage && !active);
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
