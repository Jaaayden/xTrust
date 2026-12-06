#ifndef UPDATEDIALOG_H
#define UPDATEDIALOG_H

#include <QDialog>
#include <QString>

#include "infrastructure/update/updatechecker.h"

class AppUpdater;
class QCloseEvent;
class QLabel;
class QProgressBar;
class QPushButton;
class QTextBrowser;

class UpdateDialog : public QDialog
{
    Q_OBJECT

public:
    explicit UpdateDialog(
        const QString &currentVersion,
        const ReleaseInfo &releaseInfo,
        QWidget *parent = nullptr
    );

signals:
    void installAndRestartRequested();

protected:
    void closeEvent(QCloseEvent *event) override;

public slots:
    void reject() override;

private slots:
    void handlePrimaryButtonClicked();
    void openReleasePage();
    void updateProgress(qint64 bytesReceived, qint64 bytesTotal);
    void handleStatusChanged(const QString &status);
    void handleReadyToInstall(const QString &filePath);
    void handleDownloadFailed(const QString &errorMessage);
    void handleDownloadCancelled();

private:
    void setIdleUiState();
    void setDownloadingUiState();
    void showError(const QString &message);
    void clearError();

    ReleaseInfo release;
    AppUpdater *updater = nullptr;
    bool hasMatchingAsset = false;

    QLabel *titleLabel = nullptr;
    QLabel *versionLabel = nullptr;
    QTextBrowser *releaseNotesBrowser = nullptr;
    QLabel *statusLabel = nullptr;
    QProgressBar *progressBar = nullptr;
    QLabel *bytesLabel = nullptr;
    QLabel *errorLabel = nullptr;
    QPushButton *browserButton = nullptr;
    QPushButton *laterButton = nullptr;
    QPushButton *primaryButton = nullptr;
};

#endif // UPDATEDIALOG_H
