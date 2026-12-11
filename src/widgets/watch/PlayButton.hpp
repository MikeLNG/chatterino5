#pragma once

#include <QWidget>

#include <functional>

class QVariantAnimation;

namespace chatterino::watch {

/// The big round ⏸ / ▶ button in the middle of a video. The whole ring
/// around it (RING_RADIUS) is clickable. Faint while the mouse is anywhere
/// over the video, solid inside the ring; grows when pointed at, pops when
/// clicked.
class PlayButton : public QWidget
{
public:
    /// Clicks and hovering count anywhere within this distance of the
    /// middle (px).
    static constexpr int RING_RADIUS = 120;

    explicit PlayButton(QWidget *parent);

    /// Called on click.
    std::function<void()> onClick;

    /// Shows ▶ while paused, ⏸ while playing.
    void setPaused(bool paused);

    /// Fades to this opacity: 0 = hidden, a little = a hint, 1 = solid.
    void setLevel(double level);

    /// Whether the mouse is over the button itself.
    bool isHovered() const;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    bool inCircle(const QPointF &pos) const;
    void animateScale(qreal from, qreal to, int ms);

    bool paused_ = false;
    bool hovered_ = false;
    bool pressed_ = false;
    double level_ = 0;
    qreal opacity_ = 0;
    qreal scale_ = 1;

    QVariantAnimation *fade_;
    QVariantAnimation *pop_;
};

}  // namespace chatterino::watch
