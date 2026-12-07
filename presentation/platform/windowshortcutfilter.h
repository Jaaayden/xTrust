#ifndef WINDOWSHORTCUTFILTER_H
#define WINDOWSHORTCUTFILTER_H

#include <functional>

#include <QObject>

class QEvent;
class QKeyEvent;
class QWidget;

class WindowShortcutFilter : public QObject
{
    Q_OBJECT

public:
    using MinimizeHandler = std::function<bool(QWidget *)>;

    explicit WindowShortcutFilter(QObject *parent = nullptr, MinimizeHandler minimizeHandler = {});

    void setMinimizeHandler(MinimizeHandler handler);

    static bool isCloseWindowShortcut(const QKeyEvent *event);
    static bool isMinimizeWindowShortcut(const QKeyEvent *event);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    MinimizeHandler minimizeHandler;
};

#endif // WINDOWSHORTCUTFILTER_H
