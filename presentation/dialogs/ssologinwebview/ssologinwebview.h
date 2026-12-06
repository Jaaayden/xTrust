#ifndef SSOLOGINWEBVIEW_H
#define SSOLOGINWEBVIEW_H

#include <QCloseEvent>
#include <QDialog>
#include <QString>
#include <QUrl>

class QWebEnginePage;
class QWebEngineProfile;

namespace Ui
{
class SsoLoginWebView;
}

class SsoLoginWebView : public QDialog
{
    Q_OBJECT

public:
    explicit SsoLoginWebView(
        QWidget *parent = nullptr,
        const QString &profileId = {}
    );
    ~SsoLoginWebView() override;

    void setInitialUrl(const QUrl &url);
    void setCallbackServerUrl(const QUrl &url);
    QUrl currentUrl() const;

signals:
    void loginCompleted(const QString &url);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void setupProfilePage(const QString &profileId);
    void setupConnections();
    bool isCallbackUrl(const QUrl &url) const;

    Ui::SsoLoginWebView *ui;
    QWebEngineProfile *webEngineProfile = nullptr;
    QWebEnginePage *webEnginePage = nullptr;
    QUrl callbackServerUrl;
    bool loginCompletedEmitted = false;
};

#endif // SSOLOGINWEBVIEW_H
