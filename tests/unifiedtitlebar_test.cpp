#include <QApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include "infrastructure/platform/macappintegration.h"
#include "presentation/platform/unifiedheaderhittest.h"

namespace
{
bool expect(bool condition, const char *message)
{
    if (!condition)
    {
        qCritical().noquote() << message;
        return false;
    }
    return true;
}

bool testSafeAreaOffsetHitTest()
{
    QMainWindow window;
    window.resize(1000, 660);
    window.setContentsMargins(0, 28, 0, 0);

    auto *centralWidget = new QWidget(&window);
    auto *pageLayout = new QVBoxLayout(centralWidget);
    pageLayout->setContentsMargins(18, 4, 18, 18);

    auto *headerLayout = new QHBoxLayout();
    auto *titleLabel = new QLabel(QStringLiteral("xTrust"), centralWidget);
    auto *actionButton = new QPushButton(QStringLiteral("新建配置"), centralWidget);
    actionButton->setFixedSize(110, 32);
    headerLayout->addWidget(titleLabel);
    headerLayout->addStretch(1);
    headerLayout->addWidget(actionButton);

    auto *bodyFiller = new QWidget(centralWidget);
    pageLayout->addLayout(headerLayout);
    pageLayout->addWidget(bodyFiller, 1);

    window.setCentralWidget(centralWidget);
    window.show();
    QApplication::processEvents();

    if (!expect(centralWidget->pos().y() == 28, "centralWidget should be offset by 28px safe-area top margin"))
    {
        return false;
    }

    const QRect headerRect = headerLayout->geometry();
    auto hitTest = [&](const QPoint &pos) {
        return isPointInUnifiedDraggableHeader(&window, centralWidget, headerRect, pos, 8);
    };

    if (!expect(hitTest(QPoint(80, 14)), "Top strip (80, 14) above centralWidget should be draggable"))
    {
        return false;
    }
    if (!expect(hitTest(QPoint(400, 14)), "Top strip (400, 14) above centralWidget should be draggable"))
    {
        return false;
    }
    if (!expect(hitTest(QPoint(400, 48)), "Empty header row (400, 48) should be draggable"))
    {
        return false;
    }

    const QPoint buttonCenter = actionButton->mapTo(&window, actionButton->rect().center());
    if (!expect(!hitTest(buttonCenter), "Interactive header button center should not be draggable"))
    {
        return false;
    }
    if (!expect(!hitTest(QPoint(400, 200)), "Body point (400, 200) below header should not be draggable"))
    {
        return false;
    }
    if (!expect(!hitTest(QPoint(-1, 14)) && !hitTest(QPoint(400, -1)), "Out-of-bounds points should not be draggable"))
    {
        return false;
    }

    window.close();
    return true;
}

bool testLiveCocoaUnifiedTitleBar()
{
    if (QGuiApplication::platformName().compare(QStringLiteral("cocoa"), Qt::CaseInsensitive) != 0)
    {
        return true;
    }

    QMainWindow window;
    window.resize(1000, 660);
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    window.setWindowFlag(Qt::ExpandedClientAreaHint, true);
    window.setWindowFlag(Qt::NoTitleBarBackgroundHint, true);
#endif

    auto *centralWidget = new QWidget(&window);
    auto *pageLayout = new QVBoxLayout(centralWidget);
    pageLayout->setContentsMargins(18, 4, 18, 18);

    auto *headerLayout = new QHBoxLayout();
    auto *titleLabel = new QLabel(QStringLiteral("xTrust"), centralWidget);
    auto *actionButton = new QPushButton(QStringLiteral("新建配置"), centralWidget);
    actionButton->setFixedSize(110, 32);
    headerLayout->addWidget(titleLabel);
    headerLayout->addStretch(1);
    headerLayout->addWidget(actionButton);

    auto *bodyFiller = new QWidget(centralWidget);
    pageLayout->addLayout(headerLayout);
    pageLayout->addWidget(bodyFiller, 1);

    window.setCentralWidget(centralWidget);

    MacAppIntegration::configureUnifiedTitleBar(
        &window,
        [&window, centralWidget, headerLayout](const QPoint &pos) {
            return isPointInUnifiedDraggableHeader(
                &window,
                centralWidget,
                headerLayout->geometry(),
                pos,
                8
            );
        }
    );

    window.show();
    MacAppIntegration::configureUnifiedTitleBar(&window);

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 150)
    {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        if (centralWidget->pos().y() > 0)
        {
            break;
        }
    }
    QApplication::processEvents();

    bool ok = true;
    ok &= expect(centralWidget->pos().y() > 0, "Cocoa ExpandedClientAreaHint centralWidget->pos().y() should be > 0");

    // Traffic lights + gap + top window resize edge
    ok &= expect(!MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(14, 14)), "Close button should not trigger drag");
    ok &= expect(!MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(34, 14)), "Minimize button should not trigger drag");
    ok &= expect(!MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(54, 14)), "Zoom button should not trigger drag");
    ok &= expect(!MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(24, 14)), "Traffic-light gap should not trigger drag");
    ok &= expect(!MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(400, 1)), "Top 3px resize edge should not trigger drag");

    // Draggable traffic-light-level top strip
    ok &= expect(MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(80, 14)), "Cocoa top strip (80, 14) should be draggable");
    ok &= expect(MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(400, 14)), "Cocoa top strip (400, 14) should be draggable");
    ok &= expect(MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(850, 14)), "Cocoa top strip (850, 14) should be draggable");
    ok &= expect(MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(400, 5)), "Cocoa top strip (400, 5) should be draggable");
    ok &= expect(MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(400, 25)), "Cocoa top strip (400, 25) should be draggable");

    // Draggable header row empty space & non-draggable interactive controls / body
    ok &= expect(MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(400, 48)), "Cocoa header empty space (400, 48) should be draggable");
    const QPoint buttonCenter = actionButton->mapTo(&window, actionButton->rect().center());
    ok &= expect(!MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, buttonCenter), "Cocoa header button should not trigger drag");
    ok &= expect(!MacAppIntegration::isUnifiedTitleBarPointDraggable(&window, QPoint(400, 200)), "Cocoa body point (400, 200) should not trigger drag");

    MacAppIntegration::removeUnifiedTitleBar(&window);
    window.close();
    return ok;
}
} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    if (!testSafeAreaOffsetHitTest())
    {
        return 1;
    }
    if (!testLiveCocoaUnifiedTitleBar())
    {
        return 1;
    }
    return 0;
}
