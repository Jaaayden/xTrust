#include "presentation/platform/windowshortcutfilter.h"

#include <QApplication>
#include <QDialog>
#include <QEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMainWindow>
#include <QWidget>

#include <utility>

WindowShortcutFilter::WindowShortcutFilter(QObject *parent, MinimizeHandler minimizeHandler)
    : QObject(parent),
      minimizeHandler(std::move(minimizeHandler))
{
}

void WindowShortcutFilter::setMinimizeHandler(MinimizeHandler handler)
{
    minimizeHandler = std::move(handler);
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

    if (event->type() == QEvent::KeyPress && QApplication::activePopupWidget() == nullptr)
    {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        QWidget *activeWindow = QApplication::activeWindow();
        if (qobject_cast<QDialog *>(activeWindow) != nullptr
            || qobject_cast<QMainWindow *>(activeWindow) != nullptr)
        {
            if (isCloseWindowShortcut(keyEvent))
            {
                activeWindow->close();
                return true;
            }
            if (isMinimizeWindowShortcut(keyEvent)
                && (activeWindow->windowFlags() & Qt::WindowMinimizeButtonHint))
            {
                if (minimizeHandler && minimizeHandler(activeWindow))
                {
                    return true;
                }
                activeWindow->showMinimized();
                return true;
            }
        }
    }

    return QObject::eventFilter(watched, event);
}
