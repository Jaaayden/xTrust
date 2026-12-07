#include "presentation/widgets/toggleswitch.h"

#include <QColor>
#include <QEasingCurve>
#include <QEvent>
#include <QGuiApplication>
#include <QPainter>
#include <QPaintEvent>
#include <QStyleHints>
#include <QVariantAnimation>

namespace
{
constexpr int TrackWidth = 42;
constexpr int TrackHeight = 24;
constexpr int KnobMargin = 2;
constexpr int KnobDiameter = TrackHeight - KnobMargin * 2;
constexpr int AnimationDurationMs = 140;

QColor lerpColor(const QColor &from, const QColor &to, qreal t)
{
    return QColor::fromRgbF(
        from.redF() + (to.redF() - from.redF()) * t,
        from.greenF() + (to.greenF() - from.greenF()) * t,
        from.blueF() + (to.blueF() - from.blueF()) * t,
        from.alphaF() + (to.alphaF() - from.alphaF()) * t
    );
}
} // namespace

ToggleSwitch::ToggleSwitch(QWidget *parent)
    : QAbstractButton(parent),
      knobAnimation(new QVariantAnimation(this))
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    knobAnimation->setDuration(AnimationDurationMs);
    knobAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connect(knobAnimation, &QVariantAnimation::valueChanged, this,
            [this](const QVariant &value)
            {
                currentKnobPosition = value.toReal();
                update();
            });
}

QSize ToggleSwitch::sizeHint() const
{
    return QSize(TrackWidth, TrackHeight);
}

QSize ToggleSwitch::minimumSizeHint() const
{
    return sizeHint();
}

qreal ToggleSwitch::knobPosition() const
{
    return currentKnobPosition;
}

void ToggleSwitch::setKnobPosition(qreal position)
{
    currentKnobPosition = qBound<qreal>(0.0, position, 1.0);
    update();
}

void ToggleSwitch::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (!isEnabled())
    {
        painter.setOpacity(0.45);
    }

    const bool isDark =
        QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;

    const QColor offColor = isDark ? QColor(QStringLiteral("#30363D"))
                                   : QColor(QStringLiteral("#D0D5DD"));
    const QColor onColor = isDark ? QColor(QStringLiteral("#3B82F6"))
                                  : QColor(QStringLiteral("#2563EB"));
    QColor trackColor = lerpColor(offColor, onColor, currentKnobPosition);
    if (isDown() && isEnabled())
    {
        trackColor = isDark ? trackColor.lighter(110) : trackColor.darker(108);
    }

    const QRectF trackRect(
        (width() - TrackWidth) / 2.0,
        (height() - TrackHeight) / 2.0,
        TrackWidth,
        TrackHeight
    );
    const qreal trackRadius = TrackHeight / 2.0;

    painter.setPen(Qt::NoPen);
    painter.setBrush(trackColor);
    painter.drawRoundedRect(trackRect, trackRadius, trackRadius);

    const qreal minX = trackRect.left() + KnobMargin;
    const qreal maxX = trackRect.right() - KnobMargin - KnobDiameter;
    const qreal knobX = minX + (maxX - minX) * currentKnobPosition;
    const qreal knobY = trackRect.top() + KnobMargin;
    const QRectF knobRect(knobX, knobY, KnobDiameter, KnobDiameter);

    // Subtle elevation shadow under knob
    painter.setBrush(QColor(0, 0, 0, isDark ? 65 : 28));
    painter.drawEllipse(knobRect.translated(0.0, 1.0));

    painter.setBrush(QColor(QStringLiteral("#FFFFFF")));
    painter.drawEllipse(knobRect);
}

void ToggleSwitch::checkStateSet()
{
    QAbstractButton::checkStateSet();
    animateToChecked(isChecked(), !isVisible());
}

void ToggleSwitch::nextCheckState()
{
    QAbstractButton::nextCheckState();
    animateToChecked(isChecked(), false);
}

void ToggleSwitch::changeEvent(QEvent *event)
{
    QAbstractButton::changeEvent(event);
    if (event != nullptr
        && (event->type() == QEvent::EnabledChange
            || event->type() == QEvent::PaletteChange
            || event->type() == QEvent::StyleChange))
    {
        update();
    }
}

void ToggleSwitch::animateToChecked(bool checked, bool immediate)
{
    const qreal target = checked ? 1.0 : 0.0;
    knobAnimation->stop();
    if (immediate)
    {
        currentKnobPosition = target;
        update();
        return;
    }
    knobAnimation->setStartValue(currentKnobPosition);
    knobAnimation->setEndValue(target);
    knobAnimation->start();
}
