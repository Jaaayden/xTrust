#ifndef PROFILECARDWIDGET_H
#define PROFILECARDWIDGET_H

#include <QFrame>
#include <QString>

#include "core/connectionsessionstate.h"

class QAction;
class QLabel;
class QMenu;
class QMouseEvent;
class QPushButton;
class QResizeEvent;
class QToolButton;

struct ProfileCardViewModel
{
    QString profileId;
    QString displayName;
    QString protocolLabel;
    QString serverAddress;
    int socksPort = 0;
    int httpPort = 0;
    bool autoConnect = false;
    bool tunEnabled = false;
    bool systemProxyOwner = false;
    bool systemProxyBusy = false;
    bool selected = false;
    bool canManage = true;
    ConnectionState state = ConnectionState::Disconnected;
};

class ProfileCardWidget : public QFrame
{
    Q_OBJECT

public:
    explicit ProfileCardWidget(QWidget *parent = nullptr);

    void setViewModel(const ProfileCardViewModel &viewModel);
    QString profileId() const;

signals:
    void selectedRequested(const QString &profileId);
    void toggleConnectionRequested(const QString &profileId);
    void openSettingsRequested(const QString &profileId);
    void openGuideRequested(const QString &profileId);
    void toggleSystemProxyRequested(const QString &profileId);
    void trustDeviceRequested(const QString &profileId);
    void untrustDeviceRequested(const QString &profileId);
    void clearClientDataRequested(const QString &profileId);
    void renameRequested(const QString &profileId);
    void deleteRequested(const QString &profileId);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void updateElidedTexts();

    QString currentProfileId;
    QString fullDisplayName;
    QString fullServerAddress;

    QLabel *statusIndicator;
    QLabel *nameLabel;
    QLabel *protocolBadge;
    QLabel *serverLabel;
    QLabel *autoConnectBadge;
    QLabel *tunBadge;
    QLabel *proxyBadge;
    QLabel *socksPortChip;
    QLabel *httpPortChip;
    QLabel *statusLabel;

    QPushButton *actionButton;
    QPushButton *settingsButton;
    QToolButton *moreButton;

    QMenu *moreMenu;
    QAction *guideAction;
    QAction *systemProxyAction;
    QAction *trustDeviceAction;
    QAction *untrustDeviceAction;
    QAction *clearCacheAction;
    QAction *renameAction;
    QAction *deleteAction;
};

#endif // PROFILECARDWIDGET_H
