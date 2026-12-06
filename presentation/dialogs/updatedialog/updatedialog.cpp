#include "presentation/dialogs/updatedialog/updatedialog.h"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

#include "application/applicationconstants.h"
#include "infrastructure/update/appupdater.h"

namespace
{
QString formatByteCount(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

QUrl resolvedReleasePageUrl(const ReleaseInfo &release)
{
    if (!release.htmlUrl.isEmpty())
    {
        const QUrl url(release.htmlUrl);
        if (url.isValid())
        {
            return url;
        }
    }
    return QUrl(
        QStringLiteral("https://github.com/%1/releases/latest")
            .arg(ApplicationConstants::RepositoryName)
    );
}
}

UpdateDialog::UpdateDialog(
    const QString &currentVersion,
    const ReleaseInfo &releaseInfo,
    QWidget *parent
)
    : QDialog(parent),
      release(releaseInfo),
      updater(new AppUpdater(this))
{
    setWindowTitle(QStringLiteral("发现新版本"));
    setMinimumSize(520, 400);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(10);

    titleLabel = new QLabel(
        QStringLiteral("发现新版本 %1").arg(release.version),
        this
    );
    QFont titleFont = titleLabel->font();
    titleFont.setPointSize(titleFont.pointSize() + 4);
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    layout->addWidget(titleLabel);

    const QString displayedCurrent =
        currentVersion.isEmpty() ? QStringLiteral("未知") : currentVersion;
    versionLabel = new QLabel(
        QStringLiteral("当前版本：%1  →  最新版本：%2")
            .arg(displayedCurrent, release.version),
        this
    );
    layout->addWidget(versionLabel);

    auto *notesCaptionLabel = new QLabel(QStringLiteral("更新日志："), this);
    layout->addWidget(notesCaptionLabel);

    releaseNotesBrowser = new QTextBrowser(this);
    releaseNotesBrowser->setOpenExternalLinks(true);
    releaseNotesBrowser->setReadOnly(true);
    if (release.releaseNotes.trimmed().isEmpty())
    {
        releaseNotesBrowser->setPlainText(QStringLiteral("暂无更新日志。"));
    }
    else
    {
        releaseNotesBrowser->setMarkdown(release.releaseNotes);
    }
    layout->addWidget(releaseNotesBrowser, 1);

    statusLabel = new QLabel(this);
    statusLabel->setWordWrap(true);
    layout->addWidget(statusLabel);

    auto *progressRow = new QHBoxLayout();
    progressRow->setSpacing(10);
    progressBar = new QProgressBar(this);
    progressBar->setRange(0, 100);
    progressBar->setValue(0);
    progressBar->setTextVisible(true);
    progressRow->addWidget(progressBar, 1);

    bytesLabel = new QLabel(this);
    bytesLabel->setMinimumWidth(140);
    bytesLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    progressRow->addWidget(bytesLabel);
    layout->addLayout(progressRow);

    errorLabel = new QLabel(this);
    errorLabel->setWordWrap(true);
    errorLabel->setStyleSheet(QStringLiteral("color: #d93025;"));
    errorLabel->hide();
    layout->addWidget(errorLabel);

    auto *buttonLayout = new QHBoxLayout();
    buttonLayout->setSpacing(8);

    browserButton = new QPushButton(QStringLiteral("浏览器打开下载页"), this);
    buttonLayout->addWidget(browserButton);
    buttonLayout->addStretch();

    laterButton = new QPushButton(QStringLiteral("稍后提醒"), this);
    buttonLayout->addWidget(laterButton);

    primaryButton = new QPushButton(QStringLiteral("立即下载并安装"), this);
    primaryButton->setDefault(true);
    buttonLayout->addWidget(primaryButton);

    layout->addLayout(buttonLayout);

    connect(browserButton, &QPushButton::clicked,
            this, &UpdateDialog::openReleasePage);
    connect(laterButton, &QPushButton::clicked,
            this, &UpdateDialog::reject);
    connect(primaryButton, &QPushButton::clicked,
            this, &UpdateDialog::handlePrimaryButtonClicked);

    connect(updater, &AppUpdater::downloadProgress,
            this, &UpdateDialog::updateProgress);
    connect(updater, &AppUpdater::statusChanged,
            this, &UpdateDialog::handleStatusChanged);
    connect(updater, &AppUpdater::readyToInstall,
            this, &UpdateDialog::handleReadyToInstall);
    connect(updater, &AppUpdater::failed,
            this, &UpdateDialog::handleDownloadFailed);
    connect(updater, &AppUpdater::cancelled,
            this, &UpdateDialog::handleDownloadCancelled);

    const std::optional<ReleaseAsset> asset = AppUpdater::selectReleaseAsset(release);
    hasMatchingAsset = asset.has_value();
    setIdleUiState();
    if (hasMatchingAsset)
    {
        const QString sizeSuffix = asset->size > 0
            ? QStringLiteral(" (%1)").arg(formatByteCount(asset->size))
            : QString();
        statusLabel->setText(
            QStringLiteral("将下载安装包：%1%2").arg(asset->name, sizeSuffix)
        );
    }
    else
    {
        showError(
            QStringLiteral("当前系统架构暂无可用的自动更新安装包，请点击「浏览器打开下载页」手动下载。")
        );
    }
}

void UpdateDialog::closeEvent(QCloseEvent *event)
{
    if (updater->isBusy())
    {
        updater->cancel();
    }
    QDialog::closeEvent(event);
}

void UpdateDialog::reject()
{
    if (updater->isBusy())
    {
        updater->cancel();
        return;
    }
    QDialog::reject();
}

void UpdateDialog::handlePrimaryButtonClicked()
{
    if (updater->isBusy())
    {
        updater->cancel();
        return;
    }

    clearError();
    setDownloadingUiState();
    updater->startDownload(release);
}

void UpdateDialog::openReleasePage()
{
    QDesktopServices::openUrl(resolvedReleasePageUrl(release));
}

void UpdateDialog::updateProgress(qint64 bytesReceived, qint64 bytesTotal)
{
    if (bytesTotal > 0)
    {
        const int percent = static_cast<int>(
            qBound(qint64(0), (bytesReceived * 100) / bytesTotal, qint64(100))
        );
        progressBar->setRange(0, 100);
        progressBar->setValue(percent);
        bytesLabel->setText(
            QStringLiteral("%1 / %2")
                .arg(formatByteCount(bytesReceived), formatByteCount(bytesTotal))
        );
    }
    else
    {
        progressBar->setRange(0, 0);
        bytesLabel->setText(formatByteCount(bytesReceived));
    }
}

void UpdateDialog::handleStatusChanged(const QString &status)
{
    statusLabel->setText(status);
}

void UpdateDialog::handleReadyToInstall(const QString &filePath)
{
    QString installError;
    if (!updater->launchInstallerAndExit(filePath, &installError))
    {
        setIdleUiState();
        showError(installError);
        return;
    }

    emit installAndRestartRequested();
    accept();
}

void UpdateDialog::handleDownloadFailed(const QString &errorMessage)
{
    setIdleUiState();
    showError(errorMessage);
}

void UpdateDialog::handleDownloadCancelled()
{
    setIdleUiState();
    clearError();
}

void UpdateDialog::setIdleUiState()
{
    progressBar->hide();
    progressBar->setRange(0, 100);
    progressBar->setValue(0);
    bytesLabel->hide();
    bytesLabel->clear();

    laterButton->setEnabled(true);
    primaryButton->setText(QStringLiteral("立即下载并安装"));
    primaryButton->setEnabled(hasMatchingAsset);
}

void UpdateDialog::setDownloadingUiState()
{
    progressBar->setRange(0, 100);
    progressBar->setValue(0);
    progressBar->show();
    bytesLabel->setText(QStringLiteral("准备中..."));
    bytesLabel->show();

    laterButton->setEnabled(false);
    primaryButton->setText(QStringLiteral("取消"));
    primaryButton->setEnabled(true);
}

void UpdateDialog::showError(const QString &message)
{
    errorLabel->setText(message);
    errorLabel->show();
}

void UpdateDialog::clearError()
{
    errorLabel->clear();
    errorLabel->hide();
}
