#include "widgets/watch/PlayButton.hpp"

#include <QEasingCurve>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>

namespace chatterino::watch {

namespace {

/// The widget covers the whole clickable ring.
constexpr int SIZE = PlayButton::RING_RADIUS * 2;
/// The visible button.
constexpr qreal RADIUS = 34;
constexpr qreal HOVER_SCALE = 1.12;

}  // namespace

PlayButton::PlayButton(QWidget *parent)
    : QWidget(parent)
    , fade_(new QVariantAnimation(this))
    , pop_(new QVariantAnimation(this))
{
    this->setFixedSize(SIZE, SIZE);
    this->setAttribute(Qt::WA_NoSystemBackground);
    this->setMouseTracking(true);
    this->hide();

    this->fade_->setEasingCurve(QEasingCurve::OutCubic);
    QObject::connect(this->fade_, &QVariantAnimation::valueChanged, this,
                     [this](const QVariant &v) {
                         this->opacity_ = v.toReal();
                         this->update();
                     });
    QObject::connect(this->fade_, &QVariantAnimation::finished, this, [this] {
        if (this->level_ <= 0)
        {
            this->hide();
        }
    });

    QObject::connect(this->pop_, &QVariantAnimation::valueChanged, this,
                     [this](const QVariant &v) {
                         this->scale_ = v.toReal();
                         this->update();
                     });
}

void PlayButton::setPaused(bool paused)
{
    this->paused_ = paused;
    this->update();
}

void PlayButton::setLevel(double level)
{
    if (qFuzzyCompare(this->level_ + 1, level + 1))
    {
        return;
    }
    const bool fadingIn = level > this->level_;
    this->level_ = level;
    if (level > 0)
    {
        this->show();
        this->raise();
    }
    this->fade_->stop();
    this->fade_->setStartValue(this->opacity_);
    this->fade_->setEndValue(level);
    this->fade_->setDuration(fadingIn ? 150 : 400);
    this->fade_->start();
}

bool PlayButton::isHovered() const
{
    return this->hovered_;
}

bool PlayButton::inCircle(const QPointF &pos) const
{
    // The whole ring counts, not just the drawn button.
    const QPointF d = pos - QPointF(SIZE / 2.0, SIZE / 2.0);
    const qreal r = RING_RADIUS;
    return d.x() * d.x() + d.y() * d.y() <= r * r;
}

void PlayButton::animateScale(qreal from, qreal to, int ms)
{
    this->pop_->stop();
    this->pop_->setStartValue(from);
    this->pop_->setEndValue(to);
    this->pop_->setDuration(ms);
    this->pop_->setEasingCurve(to > from ? QEasingCurve::OutBack
                                         : QEasingCurve::OutCubic);
    this->pop_->start();
}

void PlayButton::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(this->opacity_);

    const QPointF c(SIZE / 2.0, SIZE / 2.0);
    const qreal r = RADIUS * this->scale_;

    // Soft shadow, so it stands out on bright, busy video.
    painter.setPen(Qt::NoPen);
    for (int i = 6; i >= 1; i--)
    {
        painter.setBrush(QColor(0, 0, 0, 14));
        painter.drawEllipse(c, r + i, r + i);
    }
    // The disc, with a thin white outline.
    painter.setPen(QPen(QColor(255, 255, 255, this->hovered_ ? 230 : 170),
                        this->hovered_ ? 2.0 : 1.5));
    painter.setBrush(QColor(0, 0, 0, this->hovered_ ? 200 : 150));
    painter.drawEllipse(c, r, r);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255, this->hovered_ ? 255 : 230));
    if (this->paused_)
    {
        // ▶, nudged right so it looks centred.
        const qreal h = r * 0.95;
        const qreal x = c.x() - h * 0.36;
        QPainterPath path;
        path.moveTo(x, c.y() - h / 2);
        path.lineTo(x + h * 0.87, c.y());
        path.lineTo(x, c.y() + h / 2);
        path.closeSubpath();
        painter.drawPath(path);
    }
    else
    {
        // ⏸
        const qreal h = r * 0.9;
        const qreal w = r * 0.24;
        const qreal gap = r * 0.22;
        painter.drawRoundedRect(
            QRectF(c.x() - gap / 2 - w, c.y() - h / 2, w, h), 2, 2);
        painter.drawRoundedRect(QRectF(c.x() + gap / 2, c.y() - h / 2, w, h), 2,
                                2);
    }
}

void PlayButton::mouseMoveEvent(QMouseEvent *event)
{
    const bool inside = this->inCircle(event->position());
    if (inside != this->hovered_)
    {
        this->hovered_ = inside;
        if (inside)
        {
            this->setCursor(Qt::PointingHandCursor);
        }
        else
        {
            this->unsetCursor();
        }
        if (!this->pressed_)
        {
            this->animateScale(this->scale_, inside ? HOVER_SCALE : 1.0, 150);
        }
        this->update();
    }
    // Let the video see the movement too, so the button stays visible.
    event->ignore();
}

void PlayButton::leaveEvent(QEvent *event)
{
    if (this->hovered_)
    {
        this->hovered_ = false;
        this->pressed_ = false;
        this->unsetCursor();
        this->animateScale(this->scale_, 1.0, 150);
    }
    QWidget::leaveEvent(event);
}

void PlayButton::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && this->inCircle(event->position()))
    {
        this->pressed_ = true;
        this->animateScale(this->scale_, 0.86, 80);
        event->accept();
        return;
    }
    // Outside the circle: behave like the video underneath.
    event->ignore();
}

void PlayButton::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && this->pressed_)
    {
        this->pressed_ = false;
        const bool inside = this->inCircle(event->position());
        this->animateScale(this->scale_,
                           inside || this->hovered_ ? HOVER_SCALE : 1.0, 220);
        if (inside && this->onClick)
        {
            this->onClick();
        }
        event->accept();
        return;
    }
    event->ignore();
}

void PlayButton::mouseDoubleClickEvent(QMouseEvent *event)
{
    // A quick second click on the button is just another click, never
    // full screen.
    if (event->button() == Qt::LeftButton && this->inCircle(event->position()))
    {
        this->mousePressEvent(event);
        return;
    }
    event->ignore();
}

}  // namespace chatterino::watch
