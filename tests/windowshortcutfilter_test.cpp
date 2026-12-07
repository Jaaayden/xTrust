#include <QApplication>
#include <QDebug>
#include <QDialog>
#include <QKeyEvent>
#include <QMainWindow>

#include "presentation/platform/windowshortcutfilter.h"

namespace
{
bool testShortcutMatchers()
{
    QKeyEvent closeW(QEvent::KeyPress, Qt::Key_W, Qt::ControlModifier);
    if (!WindowShortcutFilter::isCloseWindowShortcut(&closeW))
    {
        qCritical() << "Ctrl/Cmd+W should match close shortcut";
        return false;
    }

    QKeyEvent shiftW(QEvent::KeyPress, Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
    if (WindowShortcutFilter::isCloseWindowShortcut(&shiftW))
    {
        qCritical() << "Ctrl/Cmd+Shift+W should not match close shortcut";
        return false;
    }

    QKeyEvent plainW(QEvent::KeyPress, Qt::Key_W, Qt::NoModifier);
    if (WindowShortcutFilter::isCloseWindowShortcut(&plainW))
    {
        qCritical() << "Plain W should not match close shortcut";
        return false;
    }

    QKeyEvent minM(QEvent::KeyPress, Qt::Key_M, Qt::ControlModifier);
    if (!WindowShortcutFilter::isMinimizeWindowShortcut(&minM))
    {
        qCritical() << "Ctrl/Cmd+M should match minimize shortcut";
        return false;
    }

    if (WindowShortcutFilter::isCloseWindowShortcut(nullptr)
        || WindowShortcutFilter::isMinimizeWindowShortcut(nullptr))
    {
        qCritical() << "Null events should not match shortcuts";
        return false;
    }

    return true;
}

bool testFilterClosesActiveDialogOnShortcut()
{
    WindowShortcutFilter filter;
    qApp->installEventFilter(&filter);

    QDialog dialog;
    dialog.show();
    QApplication::setActiveWindow(&dialog);
    QApplication::processEvents();

    QKeyEvent plainA(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier);
    QApplication::sendEvent(&dialog, &plainA);
    QApplication::processEvents();
    if (!dialog.isVisible())
    {
        qCritical() << "Plain key press should not close active dialog";
        qApp->removeEventFilter(&filter);
        return false;
    }

    QKeyEvent closeEvent(QEvent::KeyPress, Qt::Key_W, Qt::ControlModifier);
    QApplication::sendEvent(&dialog, &closeEvent);
    QApplication::processEvents();
    if (dialog.isVisible())
    {
        qCritical() << "Ctrl/Cmd+W should close active dialog";
        qApp->removeEventFilter(&filter);
        return false;
    }

    qApp->removeEventFilter(&filter);
    return true;
}

bool testFilterClosesActiveMainWindowOnShortcut()
{
    WindowShortcutFilter filter;
    qApp->installEventFilter(&filter);

    QMainWindow mainWindow;
    mainWindow.show();
    mainWindow.activateWindow();
    QApplication::processEvents();

    QKeyEvent closeEvent(QEvent::KeyPress, Qt::Key_W, Qt::ControlModifier);
    QApplication::sendEvent(&mainWindow, &closeEvent);
    QApplication::processEvents();
    if (mainWindow.isVisible())
    {
        qCritical() << "Ctrl/Cmd+W should close active main window";
        qApp->removeEventFilter(&filter);
        return false;
    }

    qApp->removeEventFilter(&filter);
    return true;
}

bool testFilterUsesCustomMinimizeHandler()
{
    int handlerCalls = 0;
    QWidget *handledWidget = nullptr;
    WindowShortcutFilter filter(nullptr, [&](QWidget *widget)
    {
        ++handlerCalls;
        handledWidget = widget;
        if (widget != nullptr)
        {
            widget->hide();
        }
        return true;
    });
    qApp->installEventFilter(&filter);

    QMainWindow mainWindow;
    mainWindow.show();
    mainWindow.activateWindow();
    QApplication::processEvents();

    QKeyEvent minimizeEvent(QEvent::KeyPress, Qt::Key_M, Qt::ControlModifier);
    QApplication::sendEvent(&mainWindow, &minimizeEvent);
    QApplication::processEvents();
    if (handlerCalls != 1 || handledWidget != &mainWindow || mainWindow.isMinimized() || mainWindow.isVisible())
    {
        qCritical() << "Custom minimize handler should intercept Ctrl/Cmd+M without minimizing";
        qApp->removeEventFilter(&filter);
        return false;
    }

    qApp->removeEventFilter(&filter);
    return true;
}
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    return testShortcutMatchers()
        && testFilterClosesActiveDialogOnShortcut()
        && testFilterClosesActiveMainWindowOnShortcut()
        && testFilterUsesCustomMinimizeHandler() ? 0 : 1;
}
