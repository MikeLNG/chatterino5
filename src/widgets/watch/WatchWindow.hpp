// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWindow.hpp"
#include "widgets/watch/WatchDialog.hpp"

#include <QJsonObject>
#include <QList>
#include <QPointer>

#include <functional>

class QLabel;
class QSplitter;
class QToolButton;

namespace chatterino::watch {

class WatchPane;

/// The Watch window: 1-4 streams, each with its chat, arranged for a tall
/// monitor such as the LG DualUp.
class WatchWindow : public BaseWindow
{
    Q_OBJECT

public:
    WatchWindow();
    ~WatchWindow() override;

    /// The Watch window last used (any open one if that was closed), or
    /// nullptr.
    static WatchWindow *instance();

    /// Shows the Watch dialog. If channel is given, it is put in pane 1.
    /// On "Watch", opens (or reuses) the Watch window.
    static void openDialog(QWidget *parent, const QString &channel = {});

    /// Opens a new Watch window (others stay open) and plays request.
    static WatchWindow *openNew(const WatchRequest &request);

    /// Shows the Watch dialog prefilled with request; on "Watch", opens a new
    /// window. Returns false if cancelled.
    static bool openDialogNew(QWidget *parent, const WatchRequest &prefill);

    void apply(const WatchRequest &request);
    WatchRequest currentRequest() const;

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    WatchPane *pane(int index);
    void rebuildLayout();
    /// Fits every divider. With keepManual (window resized), dividers you
    /// dragged keep their sizes.
    void fitAll(bool keepManual = false);
    /// Keeps the title bar's buttons above the videos, not over a chat on
    /// the right.
    void updateTitleSpacer();
    void scheduleTitleSpacer();
    /// Puts one divider back where the layout has it (equal shares, or the
    /// wide row's height in Triple).
    void resetSplitter(QSplitter *splitter);
    void setActivePane(int index);
    void swapPanes(int from, int to);
    void replacePane(int index);
    void addToPane(int index);
    void flipRows();
    void flipSide();
    void toggleFullscreen();
    void saveSession();
    /// Each layout remembers the window (size, position, maximised) and
    /// every divider from when it was last used.
    QJsonObject captureLayoutState() const;
    /// The window's normal position and size, and whether it's maximised.
    /// (Not Qt's saveGeometry: with the custom title bar, restoreGeometry
    /// pushes the window down by a native title bar's height.)
    QJsonObject boundsState() const;
    /// False if bounds holds nothing usable.
    bool restoreBounds(const QJsonObject &bounds);
    /// Bounds to apply once the window is shown.
    QJsonObject pendingBounds_;
    // Bumped when saved dividers are put back, so a fit queued before that
    // (a slow window open) doesn't undo them.
    int restoreGen_ = 0;
    /// Windows: the window's last normal (not maximised) rectangle in
    /// physical pixels, from Windows itself.
    QRect lastNativeBounds_;
    void trackNativeBounds();
    void saveLayoutState();
    void restoreLayoutState(const QJsonObject &state);
    void installShortcuts();
    void updateToolbar();

    WatchLayout layout_ = WatchLayout::Single;
    bool flipRows_ = false;
    bool chatLeft_ = false;
    int activePane_ = 0;
    /// apply() has run (so layout_ is a layout in use).
    bool layoutApplied_ = false;

    QList<WatchPane *> panes_;
    QWidget *area_;
    QSplitter *root_ = nullptr;
    QWidget *titleSpacer_ = nullptr;
    bool titleSpacerPending_ = false;
    // Controls live in the title bar (Windows custom frame) or, without a
    // custom frame, in a toolbar row.
    std::function<void(const QString &)> setLayoutText_;
    /// The data all panes downloaded ("⇣ 1.4 GB total").
    std::function<void(const QString &)> setDataText_;
    QWidget *flipRowsControl_ = nullptr;
    QWidget *flipSideControl_ = nullptr;
};

}  // namespace chatterino::watch
