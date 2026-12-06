#include "ssologinwebview.h"
#include "ui_ssologinwebview.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QLineEdit>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QToolButton>
#include <QUrl>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineView>
#include <QtWebEngineCore>

namespace
{
QString safeStorageKey(const QString &profileId)
{
    QString key = profileId.isEmpty() ? QStringLiteral("default") : profileId;
    key.replace(QRegularExpression("[^A-Za-z0-9_-]"), "_");
    return key;
}
}

SsoLoginWebView::SsoLoginWebView(QWidget *parent, const QString &profileId)
    : QDialog(parent)
    , ui(new Ui::SsoLoginWebView)
{
    ui->setupUi(this);

    setAttribute(Qt::WA_DeleteOnClose);
    setModal(true);

    setupProfilePage(profileId);
    setupConnections();
}

SsoLoginWebView::~SsoLoginWebView()
{
    if (webEnginePage != nullptr)
    {
        delete webEnginePage;
        webEnginePage = nullptr;
    }
    delete ui;
    if (webEngineProfile != nullptr)
    {
        delete webEngineProfile;
        webEngineProfile = nullptr;
    }
}

void SsoLoginWebView::setupProfilePage(const QString &profileId)
{
    const QString key = safeStorageKey(profileId);
    const QString basePath =
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
        + "/webengine/" + key;
    QDir().mkpath(basePath);

    webEngineProfile = new QWebEngineProfile(QStringLiteral("ez4connect_") + key);
    webEngineProfile->setPersistentStoragePath(basePath + "/storage");
    webEngineProfile->setCachePath(basePath + "/cache");

    webEnginePage = new QWebEnginePage(webEngineProfile);
    ui->webEngineView->setPage(webEnginePage);
}

void SsoLoginWebView::setupConnections()
{
    connect(ui->backButton, &QToolButton::clicked, ui->webEngineView, &QWebEngineView::back);
    connect(ui->forwardButton, &QToolButton::clicked, ui->webEngineView, &QWebEngineView::forward);
    connect(ui->reloadButton, &QToolButton::clicked, ui->webEngineView, &QWebEngineView::reload);
    connect(ui->dialogButtonBox, &QDialogButtonBox::rejected, this, [&]()
    {
        if (!loginCompletedEmitted)
        {
            loginCompletedEmitted = true;
            emit loginCompleted(QString());
        }
    });

    connect(ui->addressLineEdit, &QLineEdit::returnPressed, this, [&]()
    {
        const QUrl target = QUrl::fromUserInput(ui->addressLineEdit->text());
        ui->webEngineView->load(target);
    });

    connect(ui->webEngineView, &QWebEngineView::urlChanged, this, [&](const QUrl &url)
    {
        ui->addressLineEdit->setText(url.toString());
    });

    connect(ui->webEngineView->page(), &QWebEnginePage::navigationRequested, this,
            [&](QWebEngineNavigationRequest &request) {
                if (request.navigationType() == QWebEngineNavigationRequest::NavigationType::RedirectNavigation &&
                    isCallbackUrl(request.url()))
                {
                    if (!loginCompletedEmitted)
                    {
                        loginCompletedEmitted = true;
                        emit loginCompleted(request.url().toString());
                    }
                    request.reject();
                    this->close();
                }
                else
                    request.accept();
            });
}

void SsoLoginWebView::setInitialUrl(const QUrl &url)
{
    if (!url.isEmpty())
    {
        ui->addressLineEdit->setText(url.toString());
        ui->webEngineView->load(url);
    }
}

void SsoLoginWebView::setCallbackServerUrl(const QUrl &url)
{
    callbackServerUrl = url;
}

bool SsoLoginWebView::isCallbackUrl(const QUrl &url) const
{
    const auto effectivePort = [](const QUrl &value)
    {
        const int defaultPort =
            value.scheme().compare("https", Qt::CaseInsensitive) == 0 ? 443 : 80;
        return value.port(defaultPort);
    };
    return url.scheme().compare(
               callbackServerUrl.scheme(),
               Qt::CaseInsensitive
           ) == 0
        && url.host().compare(
               callbackServerUrl.host(),
               Qt::CaseInsensitive
           ) == 0
        && effectivePort(url) == effectivePort(callbackServerUrl);
}

QUrl SsoLoginWebView::currentUrl() const
{
    return ui->webEngineView->url();
}

void SsoLoginWebView::closeEvent(QCloseEvent *event)
{
    if (!loginCompletedEmitted)
    {
        loginCompletedEmitted = true;
        emit loginCompleted(QString());
    }

    QDialog::closeEvent(event);
}
