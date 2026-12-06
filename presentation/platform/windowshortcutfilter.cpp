#include "presentation/platform/windowshortcutfilter.h"

#include <QApplication>
#include <QDialog>
#include <QEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QWidget>

WindowShortcutFilter::WindowShortcutFilter(
    std::function<void()> onReopenMainWindow,
    QObject *parent
)
    : QObject(parent),
      onReopenMainWindow(std::move(onReopenMainWindow))
{
}

bool WindowShortcutFilter::isCloseWindowShortcut(const QKeyEvent *event)
{
    if (event == nullptr)
    {
        return false;
    }

    if (event->matches(QKeySequence::Close))
    {
        return true;
    }

    const Qt::KeyboardModifiers relevantModifiers =
        event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier | Qt::ShiftModifier);
    return relevantModifiers == Qt::ControlModifier && event->key() == Qt::Key_W;
}

bool WindowShortcutFilter::isMinimizeWindowShortcut(const QKeyEvent *event)
{
    if (event == nullptr)
    {
        return false;
    }

    const Qt::KeyboardModifiers relevantModifiers =
        event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier | Qt::ShiftModifier);
    return relevantModifiers == Qt::ControlModifier && event->key() == Qt::Key_M;
}

bool WindowShortcutFilter::eventFilter(QObject *watched, QEvent *event)
{
    if (event == nullptr)
    {
        return QObject::eventFilter(watched, event);
    }

#ifdef Q_OS_MACOS
    if (watched == qApp && event->type() == QEvent::ApplicationActivate)
    {
        if (onReopenMainWindow)
        {
            onReopenMainWindow();
        }
        return false;
    }
#endif

    if (event->type() == QEvent::KeyPress && QApplication::activePopupWidget() == nullptr)
    {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (auto *activeDialog = qobject_cast<QDialog *>(QApplication::activeWindow()))
        {
            if (isCloseWindowShortcut(keyEvent))
            {
                activeDialog->close();
                return true;
            }
            if (isMinimizeWindowShortcut(keyEvent)
                && (activeDialog->windowFlags() & Qt::WindowMinimizeButtonHint))
            {
                activeDialog->showMinimized();
                return true;
            }
        }
    }

    return QObject::eventFilter(watched, event);
}
