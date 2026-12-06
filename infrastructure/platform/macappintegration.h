#ifndef MACAPPINTEGRATION_H
#define MACAPPINTEGRATION_H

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
}

#endif // MACAPPINTEGRATION_H
