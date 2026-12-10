#pragma once

#include <QWidget>

#include <functional>

class QVariantAnimation;

namespace chatterino::watch {

/// The big round ⏸ / ▶ button in the middle of a video. It fades in while
/// the mouse is over the video, grows when pointed at, and pops when
/// clicked.
class PlayButton : public QWidget
{
public:
    explicit PlayButton(QWidget *parent);

    /// Called on click.
    std::function<void()> onClick;

    /// Shows ▶ while paused, ⏸ while playing.
    void setPaused(bool paused);

    /// Fades in or out.
    void setShown(bool shown);
    bool isShown() const;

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
    bool shown_ = false;
    qreal opacity_ = 0;
    qreal scale_ = 1;

    QVariantAnimation *fade_;
    QVariantAnimation *pop_;
};

}  // namespace chatterino::watch
