#ifndef WINDOWSHORTCUTFILTER_H
#define WINDOWSHORTCUTFILTER_H

#include <QObject>

class QEvent;
class QKeyEvent;

class WindowShortcutFilter : public QObject
{
    Q_OBJECT

public:
    explicit WindowShortcutFilter(QObject *parent = nullptr);

    static bool isCloseWindowShortcut(const QKeyEvent *event);
    static bool isMinimizeWindowShortcut(const QKeyEvent *event);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
};

#endif // WINDOWSHORTCUTFILTER_H
