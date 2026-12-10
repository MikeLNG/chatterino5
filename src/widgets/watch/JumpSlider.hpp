#pragma once

#include <QMouseEvent>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionSlider>

namespace chatterino::watch {

/// A slider that jumps straight to where you click (instead of stepping
/// towards it), and keeps dragging from there while the button is held.
class JumpSlider : public QSlider
{
public:
    explicit JumpSlider(Qt::Orientation orientation, QWidget *parent = nullptr)
        : QSlider(orientation, parent)
    {
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            QStyleOptionSlider opt;
            this->initStyleOption(&opt);
            const QRect handle = this->style()->subControlRect(
                QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
            if (!handle.contains(event->position().toPoint()))
            {
                const QRect groove = this->style()->subControlRect(
                    QStyle::CC_Slider, &opt, QStyle::SC_SliderGroove, this);
                const bool horizontal = this->orientation() == Qt::Horizontal;
                const int handleLen =
                    horizontal ? handle.width() : handle.height();
                const int start = horizontal ? groove.x() : groove.y();
                const int span =
                    (horizontal ? groove.width() : groove.height()) - handleLen;
                const int pos = (horizontal ? event->position().x()
                                            : event->position().y()) -
                                handleLen / 2 - start;
                this->setSliderPosition(QStyle::sliderValueFromPosition(
                    this->minimum(), this->maximum(), pos, std::max(1, span),
                    opt.upsideDown));
            }
        }
        // The handle is now under the cursor, so this starts a drag.
        QSlider::mousePressEvent(event);
    }
};

}  // namespace chatterino::watch
