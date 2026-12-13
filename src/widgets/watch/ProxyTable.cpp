// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/ProxyTable.hpp"

#include "singletons/Settings.hpp"
#include "widgets/watch/StreamResolver.hpp"
#include "widgets/watch/WatchPane.hpp"

#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPointer>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <memory>

namespace chatterino::watch {

namespace {

enum Column { ColOn = 0, ColProxy = 1, ColStatus = 2 };

const QColor OK_COLOUR("#3fb950");
const QColor FAIL_COLOUR("#f85149");
const QColor DIM_COLOUR("#8b8b96");

}  // namespace

ProxyTable::ProxyTable(Kind kind, QStringSetting &setting, QWidget *parent)
    : QWidget(parent)
    , kind_(kind)
    , setting_(setting)
    , table_(new QTableWidget(0, 3))
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    this->table_->setHorizontalHeaderLabels(
        {"On", kind == Kind::VideoSwap ? "Player (platform, type)" : "Proxy",
         "Status"});
    this->table_->verticalHeader()->setVisible(false);
    this->table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    this->table_->setSelectionMode(QAbstractItemView::SingleSelection);
    this->table_->setEditTriggers(QAbstractItemView::DoubleClicked |
                                  QAbstractItemView::EditKeyPressed);
    auto *header = this->table_->horizontalHeader();
    header->setSectionResizeMode(ColOn, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(ColProxy, QHeaderView::Stretch);
    header->setSectionResizeMode(ColStatus, QHeaderView::Interactive);
    header->resizeSection(ColStatus, 230);
    this->table_->setMinimumHeight(kind == Kind::VideoSwap ? 130 : 200);
    root->addWidget(this->table_);

    auto *buttons = new QHBoxLayout;
    auto *add = new QPushButton("+ Add");
    auto *remove = new QPushButton("Remove");
    auto *up = new QPushButton("↑ Up");
    auto *down = new QPushButton("↓ Down");
    add->setToolTip(
        kind == Kind::Playlist
            ? "e.g. eu.luminous.dev/live/$channel (add \" noparams\" at the "
              "end to send no playlist parameters)"
        : kind == Kind::Http
            ? "e.g. http://user:pass@host:port token,master,media"
            : "e.g. android autoplay, web embed, web popout");
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addStretch(1);
    buttons->addWidget(up);
    buttons->addWidget(down);
    root->addLayout(buttons);

    QObject::connect(add, &QPushButton::clicked, this, [this] {
        int row = this->addRow(true, {});
        this->table_->setCurrentCell(row, ColProxy);
        this->table_->editItem(this->table_->item(row, ColProxy));
    });
    QObject::connect(remove, &QPushButton::clicked, this, [this] {
        int row = this->table_->currentRow();
        if (row >= 0)
        {
            this->table_->removeRow(row);
            this->save();
        }
    });
    QObject::connect(up, &QPushButton::clicked, this, [this] {
        this->moveSelected(-1);
    });
    QObject::connect(down, &QPushButton::clicked, this, [this] {
        this->moveSelected(1);
    });
    QObject::connect(this->table_, &QTableWidget::itemChanged, this,
                     [this](QTableWidgetItem *item) {
                         if (this->loading_)
                         {
                             return;
                         }
                         this->save();
                         if (item->column() == ColProxy)
                         {
                             this->renderStatus(item->row());
                         }
                     });

    this->load();
}

void ProxyTable::load()
{
    this->loading_ = true;
    this->table_->setRowCount(0);
    for (auto line : this->setting_.getValue().split('\n'))
    {
        line = line.trimmed();
        if (line.isEmpty())
        {
            continue;
        }
        const bool enabled = !line.startsWith('#');
        this->addRow(enabled, enabled ? line : line.mid(1).trimmed());
    }
    this->loading_ = false;
}

int ProxyTable::addRow(bool enabled, const QString &text)
{
    const bool wasLoading = this->loading_;
    this->loading_ = true;

    int row = this->table_->rowCount();
    this->table_->insertRow(row);

    auto *on = new QTableWidgetItem;
    on->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled |
                 Qt::ItemIsSelectable);
    on->setCheckState(enabled ? Qt::Checked : Qt::Unchecked);
    this->table_->setItem(row, ColOn, on);

    auto *proxy = new QTableWidgetItem(text);
    this->table_->setItem(row, ColProxy, proxy);

    auto *status = new QTableWidgetItem;
    status->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    this->table_->setItem(row, ColStatus, status);

    this->loading_ = wasLoading;
    this->renderStatus(row);
    return row;
}

void ProxyTable::save()
{
    QStringList lines;
    for (int row = 0; row < this->table_->rowCount(); row++)
    {
        auto text = this->table_->item(row, ColProxy)->text().trimmed();
        if (text.isEmpty())
        {
            continue;
        }
        const bool on =
            this->table_->item(row, ColOn)->checkState() == Qt::Checked;
        lines.append(on ? text : QStringLiteral("#") + text);
    }
    this->setting_.setValue(lines.join('\n'));
}

void ProxyTable::moveSelected(int delta)
{
    int from = this->table_->currentRow();
    int to = from + delta;
    if (from < 0 || to < 0 || to >= this->table_->rowCount())
    {
        return;
    }

    this->loading_ = true;
    for (int col = 0; col < this->table_->columnCount(); col++)
    {
        auto *a = this->table_->takeItem(from, col);
        auto *b = this->table_->takeItem(to, col);
        this->table_->setItem(from, col, b);
        this->table_->setItem(to, col, a);
    }
    this->loading_ = false;
    this->table_->setCurrentCell(to, ColProxy);
    this->save();
}

QString ProxyTable::labelOf(const QString &text) const
{
    return this->sourceOf(text).label;
}

StreamSource ProxyTable::sourceOf(const QString &text) const
{
    switch (this->kind_)
    {
        case Kind::Playlist:
            return customProxySource(text);
        case Kind::Http:
            return httpProxySource(text);
        case Kind::VideoSwap:
        default:
            return videoSwapSource(text);
    }
}

void ProxyTable::refreshInUse()
{
    this->inUse_.clear();
    for (auto *pane : WatchPane::all())
    {
        auto label = pane->currentSourceLabel();
        if (!label.isEmpty())
        {
            this->inUse_[label].append(pane->config().channel);
        }
    }
    this->renderAll();
}

void ProxyTable::check(const QString &channel)
{
    this->refreshInUse();
    if (channel.isEmpty())
    {
        return;
    }

    const int generation = ++this->generation_;
    QPointer self(this);
    for (int row = 0; row < this->table_->rowCount(); row++)
    {
        const auto text = this->table_->item(row, ColProxy)->text().trimmed();
        if (text.isEmpty())
        {
            continue;
        }
        this->results_[text] = {Status::State::Checking, 0, {}};

        auto source = this->sourceOf(text);
        auto *resolver = new StreamResolver(this);
        auto timer = std::make_shared<QElapsedTimer>();
        timer->start();
        resolver->resolve(
            channel, source,
            [self, resolver, timer, text,
             generation](const StreamResolver::Result &result) {
                resolver->deleteLater();
                if (self == nullptr || generation != self->generation_)
                {
                    return;
                }
                Status status;
                switch (result.outcome)
                {
                    case StreamResolver::Outcome::Ok:
                        status.state = Status::State::Ok;
                        break;
                    case StreamResolver::Outcome::Offline:
                        status.state = Status::State::Offline;
                        break;
                    case StreamResolver::Outcome::Failed:
                    default:
                        status.state = Status::State::Failed;
                        break;
                }
                status.ms = timer->elapsed();
                status.error = result.error;
                self->results_[text] = status;
                self->renderAll();
            });
    }
    this->renderAll();
}

void ProxyTable::renderAll()
{
    for (int row = 0; row < this->table_->rowCount(); row++)
    {
        this->renderStatus(row);
    }
}

void ProxyTable::renderStatus(int row)
{
    auto *proxyItem = this->table_->item(row, ColProxy);
    auto *item = this->table_->item(row, ColStatus);
    if (proxyItem == nullptr || item == nullptr)
    {
        return;
    }
    const auto text = proxyItem->text().trimmed();

    QString shown;
    QString tooltip;
    QColor colour = DIM_COLOUR;
    if (this->results_.contains(text))
    {
        const auto &s = this->results_[text];
        switch (s.state)
        {
            case Status::State::Checking:
                shown = QStringLiteral("… checking");
                break;
            case Status::State::Ok:
                shown = QStringLiteral("✓ %1 ms").arg(s.ms);
                colour = OK_COLOUR;
                break;
            case Status::State::Offline:
                shown = QStringLiteral("? says the channel is offline");
                tooltip = "The proxy answered, but says the test channel "
                          "isn't live. If it is live, this proxy is broken.";
                break;
            case Status::State::Failed:
                shown = QStringLiteral("✗ %1").arg(
                    s.error.isEmpty() ? QStringLiteral("failed") : s.error);
                tooltip = s.error;
                colour = FAIL_COLOUR;
                break;
        }
    }

    const auto users = this->inUse_.value(this->labelOf(text));
    if (!users.isEmpty())
    {
        shown = QStringLiteral("▶ in use (%1)%2")
                    .arg(users.join(", "), shown.isEmpty()
                                               ? QString()
                                               : QStringLiteral(" · ") + shown);
        if (colour == DIM_COLOUR)
        {
            colour = OK_COLOUR;
        }
    }

    const bool wasLoading = this->loading_;
    this->loading_ = true;
    item->setText(shown);
    item->setToolTip(tooltip.isEmpty() ? shown : tooltip);
    item->setForeground(colour);
    this->loading_ = wasLoading;
}

}  // namespace chatterino::watch
