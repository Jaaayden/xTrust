#include <QApplication>
#include <QDebug>
#include <QDialog>
#include <QSettings>
#include <QTemporaryDir>
#include <QWidget>

#include "presentation/coordinators/authdialogcoordinator.h"
#include "presentation/dialogs/graphcaptchawindow/graphcaptchawindow.h"
#include "presentation/dialogs/loginwindow/loginwindow.h"

namespace
{
bool queuesAndLabelsConcurrentAuthDialogs()
{
    QTemporaryDir dir;
    QSettings vpn2Settings(dir.filePath("vpn2.ini"), QSettings::IniFormat);
    vpn2Settings.setValue("ZJUConnect/Protocol", "atrust");
    vpn2Settings.sync();

    QWidget parent;
    bool vpn2Active = true;
    AuthDialogCoordinator coordinator(
        &parent,
        [&vpn2Settings](const QString &id) -> QSettings *
        {
            return id == "vpn2" ? &vpn2Settings : nullptr;
        },
        [](const QString &id)
        {
            return id.isEmpty() ? QStringLiteral("默认") : id;
        },
        [&vpn2Active](const QString &id)
        {
            return id == "vpn2" ? vpn2Active : true;
        }
    );

    coordinator.requestLogin("", "alice", "pw");
    coordinator.requestGraphCaptcha("vpn2", dir.filePath("missing.jpg"));
    QApplication::processEvents();

    LoginWindow *loginDialog = parent.findChild<LoginWindow *>();
    GraphCaptchaWindow *captchaDialog = parent.findChild<GraphCaptchaWindow *>();
    if (loginDialog == nullptr || captchaDialog != nullptr)
    {
        qCritical() << "second dialog should wait while first is active";
        return false;
    }
    if (!loginDialog->windowTitle().contains("[默认]"))
    {
        qCritical() << "first dialog missing profile label:" << loginDialog->windowTitle();
        return false;
    }

    loginDialog->reject();
    QApplication::processEvents();
    QApplication::processEvents();

    captchaDialog = parent.findChild<GraphCaptchaWindow *>();
    if (captchaDialog == nullptr)
    {
        qCritical() << "queued captcha dialog did not open after first closed";
        return false;
    }
    if (!captchaDialog->windowTitle().contains("[vpn2]"))
    {
        qCritical() << "captcha dialog missing profile label:" << captchaDialog->windowTitle();
        return false;
    }

    int cancelledCount = 0;
    QObject::connect(&coordinator, &AuthDialogCoordinator::interactiveInputCancelled,
                     [&](const QString &) { ++cancelledCount; });

    vpn2Active = false;
    coordinator.cancelPendingForProfile("vpn2");
    QApplication::processEvents();
    QApplication::processEvents();

    if (parent.findChild<GraphCaptchaWindow *>() != nullptr || cancelledCount != 0)
    {
        qCritical() << "cancelPendingForProfile did not silently close active dialog";
        return false;
    }
    return true;
}
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    return queuesAndLabelsConcurrentAuthDialogs() ? 0 : 1;
}
