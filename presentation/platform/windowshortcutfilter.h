#ifndef WINDOWSHORTCUTFILTER_H
#define WINDOWSHORTCUTFILTER_H

#include <QObject>
#include <functional>

class QEvent;
class QKeyEvent;

class WindowShortcutFilter : public QObject
{
    Q_OBJECT

public:
    explicit WindowShortcutFilter(
        std::function<void()> onReopenMainWindow = {},
        QObject *parent = nullptr
    );

    static bool isCloseWindowShortcut(const QKeyEvent *event);
    static bool isMinimizeWindowShortcut(const QKeyEvent *event);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    std::function<void()> onReopenMainWindow;
};

#endif // WINDOWSHORTCUTFILTER_H
