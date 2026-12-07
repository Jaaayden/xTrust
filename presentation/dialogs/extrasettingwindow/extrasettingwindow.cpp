#include "extrasettingwindow.h"
#include "ui_extrasettingwindow.h"

#include <QFontDatabase>

ExtraSettingWindow::ExtraSettingWindow(QDialog *parent) :
    QDialog(parent),
    ui(new Ui::ExtraSettingWindow)
{
    ui->setupUi(this);

    const QFont fixedFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    ui->forwardTextEdit->setFont(fixedFont);
    ui->hostsTextEdit->setFont(fixedFont);
    ui->proxyTextEdit->setFont(fixedFont);
    ui->extraArgTextEdit->setFont(fixedFont);

    setWindowModality(Qt::ApplicationModal);
    setAttribute(Qt::WA_DeleteOnClose);

    connect(this, &QDialog::accepted, this,
            [this]()
            {
                QStringList tcpPortForwardingList;
                QStringList udpPortForwardingList;

                const QStringList portForwardingList =
                    ui->forwardTextEdit->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);

                for (const auto &forwarding : portForwardingList)
                {
                    QStringList portForwardingItem = forwarding.split(',');

                    if (portForwardingItem.size() == 3)
                    {
                        const QString proto = portForwardingItem[0].simplified();
                        if (proto == QLatin1String("TCP"))
                        {
                            tcpPortForwardingList.append(
                                portForwardingItem[1].simplified() + "-" + portForwardingItem[2].simplified()
                            );
                        }
                        else if (proto == QLatin1String("UDP"))
                        {
                            udpPortForwardingList.append(
                                portForwardingItem[1].simplified() + "-" + portForwardingItem[2].simplified()
                            );
                        }
                    }
                }

                QStringList customDnsList;
                for (const auto &hosts : ui->hostsTextEdit->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                {
                    const QStringList hostsItem = hosts.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
                    if (hostsItem.size() == 2)
                    {
                        customDnsList.append(hostsItem[1] + ":" + hostsItem[0]);
                    }
                }

                QStringList customProxyDomainsList;
                for (const auto &domain : ui->proxyTextEdit->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                {
                    const QString trimmed = domain.trimmed();
                    if (!trimmed.isEmpty())
                    {
                        customProxyDomainsList.append(trimmed);
                    }
                }

                emit applied(
                    tcpPortForwardingList.join(","),
                    udpPortForwardingList.join(","),
                    customDnsList.join(","),
                    customProxyDomainsList.join(","),
                    ui->extraArgTextEdit->toPlainText().replace(QLatin1Char('\n'), QLatin1Char(' ')).trimmed()
                );
            });

}

ExtraSettingWindow::~ExtraSettingWindow()
{
    delete ui;
}

void ExtraSettingWindow::setup(const QString& tcpPortForwarding, const QString& udpPortForwarding, const QString& customDns, const QString& customProxyDomains, const QString& extraArguments)
{
    QStringList tcpPortForwardingList = tcpPortForwarding.split(",", Qt::SkipEmptyParts);

    for (const auto &forwarding : tcpPortForwardingList)
    {
        QStringList tcpPortForwardingItem = forwarding.split("-");

        if (tcpPortForwardingItem.size() == 2)
        {
            ui->forwardTextEdit->append(
                "TCP," + tcpPortForwardingItem[0].simplified() + "," + tcpPortForwardingItem[1].simplified()
            );
        }
    }

    QStringList udpPortForwardingList = udpPortForwarding.split(",", Qt::SkipEmptyParts);

    for (const auto &forwarding : udpPortForwardingList)
    {
        QStringList udpPortForwardingItem = forwarding.split("-");

        if (udpPortForwardingItem.size() == 2)
        {
            ui->forwardTextEdit->append(
                "UDP," + udpPortForwardingItem[0].simplified() + "," + udpPortForwardingItem[1].simplified()
            );
        }
    }

    QStringList customDnsList = customDns.split(",", Qt::SkipEmptyParts);

    for (const auto &hosts : customDnsList)
    {
        QStringList hostsItem = hosts.split(":");

        if (hostsItem.size() == 2)
        {
            ui->hostsTextEdit->append(
                hostsItem[1].simplified() + " " + hostsItem[0].simplified()
            );
        }
    }

    QStringList customProxyDomainsList = customProxyDomains.split(",", Qt::SkipEmptyParts);

    for (const auto &domain : customProxyDomainsList)
    {
        const QString trimmed = domain.trimmed();
        if (!trimmed.isEmpty())
        {
            ui->proxyTextEdit->append(trimmed);
        }
    }

    ui->extraArgTextEdit->setPlainText(extraArguments);
}
