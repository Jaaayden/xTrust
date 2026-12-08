#ifndef UNIFIEDHEADERHITTEST_H
#define UNIFIEDHEADERHITTEST_H

#include <QAbstractButton>
#include <QComboBox>
#include <QLineEdit>
#include <QPoint>
#include <QRect>
#include <QWidget>

/**
 * @brief Determines whether a window-relative point lies in the draggable unified header strip.
 */
inline bool isPointInUnifiedDraggableHeader(
    const QWidget *window,
    const QWidget *centralWidget,
    const QRect &headerRectInCentral,
    const QPoint &posInWindow,
    int extraBottomPadding = 8
)
{
    if (window == nullptr || centralWidget == nullptr || !headerRectInCentral.isValid())
    {
        return false;
    }

    if (posInWindow.x() < 0
        || posInWindow.x() >= window->width()
        || posInWindow.y() < 0
        || posInWindow.y() >= window->height())
    {
        return false;
    }

    const int headerBottomInWindow =
        centralWidget->mapTo(window, QPoint(0, headerRectInCentral.bottom())).y()
        + extraBottomPadding;
    if (posInWindow.y() > headerBottomInWindow)
    {
        return false;
    }

    for (const QWidget *w = window->childAt(posInWindow);
         w != nullptr && w != window;
         w = w->parentWidget())
    {
        if (qobject_cast<const QAbstractButton *>(w) != nullptr
            || qobject_cast<const QComboBox *>(w) != nullptr
            || qobject_cast<const QLineEdit *>(w) != nullptr)
        {
            return false;
        }
    }

    return true;
}

#endif // UNIFIEDHEADERHITTEST_H
