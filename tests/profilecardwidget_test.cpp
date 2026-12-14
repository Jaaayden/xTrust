#include <QApplication>
#include <QDebug>
#include <QFile>
#include <QFontDatabase>
#include <QLayout>
#include <QVBoxLayout>
#include <QWidget>

#include "presentation/main/profilecardwidget.h"

namespace
{
bool loadMainStyleSheet(QString &outStyleSheet)
{
    auto appendFile = [&outStyleSheet](const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            qCritical() << "Failed to open stylesheet:" << path;
            return false;
        }
        outStyleSheet.append(QString::fromUtf8(file.readAll()));
        outStyleSheet.append('\n');
        return true;
    };

    if (!appendFile(QStringLiteral(":/resource/mainwindow.qss"))
        || !appendFile(QStringLiteral(":/resource/mainwindow-light.qss")))
    {
        return false;
    }

    QString monoFamily = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    monoFamily.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    monoFamily.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    outStyleSheet.replace(QStringLiteral("__MONO_FONT__"), monoFamily);
    return true;
}

bool testCardFitsCompactWidthAcrossAllStates()
{
    QString styleSheet;
    if (!loadMainStyleSheet(styleSheet))
    {
        return false;
    }

    QWidget container;
    container.setStyleSheet(styleSheet);
    container.setFixedWidth(340);

    auto *layout = new QVBoxLayout(&container);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *card = new ProfileCardWidget(&container);
    layout->addWidget(card);
    container.show();

    const QList<ConnectionState> states{
        ConnectionState::Disconnected,
        ConnectionState::Starting,
        ConnectionState::Running,
        ConnectionState::Degraded,
        ConnectionState::Stopping,
        ConnectionState::Reconnecting,
        ConnectionState::Interrupted,
        ConnectionState::Failed,
    };

    for (const ConnectionState state : states)
    {
        ProfileCardViewModel viewModel;
        viewModel.profileId = QStringLiteral("very-long-profile-identifier");
        viewModel.displayName = QStringLiteral("ShanghaiTech University Campus VPN (Long Name)");
        viewModel.protocolLabel = QStringLiteral("EasyConnect");
        viewModel.serverAddress = QStringLiteral("vpn-gateway-cluster.example.edu.cn");
        viewModel.socksPort = 65535;
        viewModel.httpPort = 65534;
        viewModel.autoConnect = true;
        viewModel.tunEnabled = true;
        viewModel.systemProxyOwner = true;
        viewModel.selected = true;
        viewModel.canManage = true;
        viewModel.state = state;

        card->setViewModel(viewModel);
        container.layout()->activate();
        QApplication::processEvents();

        if (card->minimumSizeHint().width() > 340)
        {
            qCritical() << "ProfileCardWidget minimumSizeHint width"
                        << card->minimumSizeHint().width()
                        << "exceeds 340px for state" << static_cast<int>(state);
            return false;
        }

        const QList<QWidget *> children = card->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
        for (QWidget *child : children)
        {
            if (!child->isVisibleTo(card))
            {
                continue;
            }
            if (child->geometry().right() > card->width() - 1)
            {
                qCritical() << "Child widget" << child->objectName()
                            << "overflows card width" << card->width()
                            << "with right=" << child->geometry().right()
                            << "in state" << static_cast<int>(state);
                return false;
            }
        }
    }

    return true;
}
} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    return testCardFitsCompactWidthAcrossAllStates() ? 0 : 1;
}
