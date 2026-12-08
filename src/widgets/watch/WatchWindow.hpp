// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWindow.hpp"
#include "widgets/watch/WatchDialog.hpp"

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

    /// The open Watch window, or nullptr.
    static WatchWindow *instance();

    /// Shows the Watch dialog. If channel is given, it is put in pane 1.
    /// On "Watch", opens (or reuses) the Watch window.
    static void openDialog(QWidget *parent, const QString &channel = {});

    void apply(const WatchRequest &request);
    WatchRequest currentRequest() const;

protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    WatchPane *pane(int index);
    void rebuildLayout();
    void fitAll();
    void setActivePane(int index);
    void swapPanes(int from, int to);
    void replacePane(int index);
    void flipRows();
    void flipSide();
    void toggleFullscreen();
    void saveSession();
    void installShortcuts();
    void updateToolbar();

    WatchLayout layout_ = WatchLayout::Single;
    bool flipRows_ = false;
    bool chatLeft_ = false;
    int activePane_ = 0;

    QList<WatchPane *> panes_;
    QWidget *area_;
    QSplitter *root_ = nullptr;
    // Controls live in the title bar (Windows custom frame) or, without a
    // custom frame, in a toolbar row.
    std::function<void(const QString &)> setLayoutText_;
    QWidget *flipRowsControl_ = nullptr;
    QWidget *flipSideControl_ = nullptr;
};

}  // namespace chatterino::watch
