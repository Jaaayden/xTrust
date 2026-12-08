#ifndef MACAPPINTEGRATION_H
#define MACAPPINTEGRATION_H

#include <functional>

class QMenu;
class QPoint;
class QString;
class QWidget;

namespace MacAppIntegration
{
/**
 * @brief Shows or hides the macOS Dock icon via NSApplication activation policy.
 */
void setDockIconVisible(bool visible, bool activateApp = true);

/**
 * @brief Configures a unified transparent macOS titlebar and native header drag monitoring for a top-level window.
 */
void configureUnifiedTitleBar(
    QWidget *window,
    std::function<bool(const QPoint &)> isDraggableHeaderPoint = {}
);

/**
 * @brief Removes the native header drag monitor associated with the given top-level window.
 */
void removeUnifiedTitleBar(QWidget *window);

/**
 * @brief Returns whether a window-relative point (in top-left coordinates) triggers unified titlebar dragging.
 */
bool isUnifiedTitleBarPointDraggable(QWidget *window, const QPoint &pointFromTopLeft);

/**
 * @brief Brings the application to the foreground on macOS.
 */
void activateApplication();

/**
 * @brief Intercepts macOS application reopen events so Qt restores hidden windows cleanly.
 */
void installReopenHandler(std::function<void()> onReopen);

/**
 * @brief Registers a native NSStatusItem where left-click opens the menu and right-click runs onRightClick.
 */
void setupStatusBarItem(
    QMenu *menu,
    std::function<void()> onBeforeShowMenu,
    std::function<void()> onRightClick
);

/**
 * @brief Shows or hides the native macOS menu bar item while preserving its bar position.
 */
void setStatusBarItemVisible(bool visible);

/**
 * @brief Returns whether the native macOS menu bar item is currently visible.
 */
bool isStatusBarItemVisible();

/**
 * @brief Updates the native macOS menu bar item tooltip text.
 */
void setStatusBarItemTooltip(const QString &tooltip);

/**
 * @brief Removes the native macOS menu bar item and releases associated callbacks.
 */
void destroyStatusBarItem();

/**
 * @brief Posts a native macOS user notification when running inside a bundled app.
 */
void showNotification(const QString &title, const QString &body);
}

#endif // MACAPPINTEGRATION_H
