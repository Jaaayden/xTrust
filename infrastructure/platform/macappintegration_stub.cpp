#include "infrastructure/platform/macappintegration.h"

#include <QMenu>
#include <QString>

namespace MacAppIntegration
{
void setDockIconVisible(bool, bool)
{
}

void configureUnifiedTitleBar(QWidget *)
{
}

void activateApplication()
{
}

void installReopenHandler(std::function<void()>)
{
}

void setupStatusBarItem(QMenu *, std::function<void()>, std::function<void()>)
{
}

void setStatusBarItemVisible(bool)
{
}

bool isStatusBarItemVisible()
{
    return false;
}

void setStatusBarItemTooltip(const QString &)
{
}

void destroyStatusBarItem()
{
}

void showNotification(const QString &, const QString &)
{
}
}
