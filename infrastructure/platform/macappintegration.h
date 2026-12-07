#ifndef MACAPPINTEGRATION_H
#define MACAPPINTEGRATION_H

#include <functional>

namespace MacAppIntegration
{
/**
 * @brief Shows or hides the macOS Dock icon via NSApplication activation policy.
 */
void setDockIconVisible(bool visible, bool activateApp = true);

/**
 * @brief Brings the application to the foreground on macOS.
 */
void activateApplication();

/**
 * @brief Intercepts macOS application reopen events so Qt restores hidden windows cleanly.
 */
void installReopenHandler(std::function<void()> onReopen);
}

#endif // MACAPPINTEGRATION_H
