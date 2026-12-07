#ifndef TOGGLESWITCH_H
#define TOGGLESWITCH_H

#include <QAbstractButton>

class QVariantAnimation;

/**
 * @brief Capsule-shaped animated toggle switch matching Surge / macOS settings style.
 */
class ToggleSwitch : public QAbstractButton
{
    Q_OBJECT
    Q_PROPERTY(qreal knobPosition READ knobPosition WRITE setKnobPosition)

public:
    explicit ToggleSwitch(QWidget *parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    qreal knobPosition() const;
    void setKnobPosition(qreal position);

protected:
    void paintEvent(QPaintEvent *event) override;
    void checkStateSet() override;
    void nextCheckState() override;
    void changeEvent(QEvent *event) override;

private:
    void animateToChecked(bool checked, bool immediate);

    QVariantAnimation *knobAnimation = nullptr;
    qreal currentKnobPosition = 0.0;
};

#endif // TOGGLESWITCH_H
