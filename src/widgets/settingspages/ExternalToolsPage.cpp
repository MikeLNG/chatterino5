// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/settingspages/ExternalToolsPage.hpp"

#include "controllers/spellcheck/SpellChecker.hpp"
#include "singletons/Paths.hpp"
#include "singletons/Settings.hpp"
#include "util/Clipboard.hpp"
#include "util/Helpers.hpp"
#include "util/ImageUploader.hpp"
#include "util/StreamLink.hpp"
#include "widgets/settingspages/SettingWidget.hpp"
#include "widgets/watch/LayoutPicker.hpp"
#include "widgets/watch/WatchAuth.hpp"

#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>

#include <algorithm>

namespace chatterino {

namespace {

inline const QStringList STREAMLINK_QUALITY = {
    "Choose", "Source", "High", "Medium", "Low", "Audio only",
};

void exportImageUploaderSettings(QWidget *parent)
{
    const auto &s = *getSettings();

    QJsonObject settingsObj = imageuploader::detail::exportSettings(s);
    QJsonDocument doc(settingsObj);
    crossPlatformCopy(doc.toJson(QJsonDocument::Indented));

    QMessageBox::information(
        parent, "Settings Exported",
        "Image uploader settings have been copied to clipboard as JSON.");
}

void importImageUploaderSettings(QWidget *parent)
{
    QString clipboardText = getClipboardText().trimmed();

    auto res = imageuploader::detail::validateImportJson(clipboardText);
    if (!res)
    {
        QMessageBox::warning(
            parent, "Import Failed",
            QString("Error validating image uploader import: %1.")
                .arg(res.error()));
        return;
    }
    const auto &settingsObj = *res;

    int ret = QMessageBox::question(
        parent, "Import Settings",
        "This will overwrite your current image uploader settings. Continue?",
        QMessageBox::Yes | QMessageBox::No);

    if (ret != QMessageBox::Yes)
    {
        return;
    }

    auto &s = *getSettings();
    if (imageuploader::detail::importSettings(settingsObj, s))
    {
        QMessageBox::information(
            parent, "Import Successful",
            "Image uploader settings have been imported successfully!");
    }
    else
    {
        QMessageBox::warning(
            parent, "Import Failed",
            "No valid image uploader settings found in the JSON.");
    }
}

}  // namespace

ExternalToolsPage::ExternalToolsPage()
    : view(GeneralPageView::withoutNavigation(this))
{
    auto *y = new QVBoxLayout;
    auto *x = new QHBoxLayout;
    x->addWidget(this->view);
    auto *z = new QFrame;
    z->setLayout(x);
    y->addWidget(z);
    this->setLayout(y);

    this->initLayout(*this->view);
}

bool ExternalToolsPage::filterElements(const QString &query)
{
    if (this->view)
    {
        return this->view->filterElements(query) || query.isEmpty();
    }

    return false;
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
void ExternalToolsPage::initLayout(GeneralPageView &layout)
{
    auto &s = *getSettings();

    {
        auto *form = new QFormLayout;
        layout.addTitle("Streamlink");
        layout.addDescription("Streamlink is a command-line utility that pipes "
                              "video streams from "
                              "various services into a video player, such as "
                              "VLC. Make sure to edit "
                              "the configuration file before you use it!");
        layout.addDescription(
            formatRichNamedLink("https://streamlink.github.io/", "Website") +
            " " +
            formatRichNamedLink(
                "https://github.com/streamlink/streamlink/releases/latest",
                "Download") +
            " " +
            formatRichNamedLink("https://streamlink.github.io/cli.html#twitch",
                                "Documentation"));

        SettingWidget::checkbox("Use custom path (Enable if using non-standard "
                                "streamlink installation path)",
                                s.streamlinkUseCustomPath)
            ->addTo(layout);

        layout.addDescription(
            QStringLiteral(
                "Chatterino expects the executable to be called \"%1\".")
                .arg(STREAMLINK_BINARY_NAME));

        layout.addLayout(form);

        SettingWidget::lineEdit(
            "Custom streamlink path", s.streamlinkPath,
            "Path to folder where Streamlink executable can be found")
            ->conditionallyEnabledBy(s.streamlinkUseCustomPath)
            ->addTo(layout, form);

        SettingWidget::dropdown("Preferred quality", s.preferredQuality)
            ->addTo(layout, form);

        SettingWidget::lineEdit("Additional options", s.streamlinkOpts, "")
            ->addTo(layout, form);
    }

    {
        layout.addTitle("Custom stream player");
        layout.addDescription(
            "You can open Twitch streams directly in any video player that has "
            "built-in Twitch support and its own URI Scheme.\nE.g.: IINA for "
            "macOS and PotPlayer (with extension) for Windows.\n\nWith this "
            "value set, you will get the option to \"Open in custom player\" "
            "when right-clicking a channel header.");

        SettingWidget::lineEdit("Custom stream player URI Scheme",
                                s.customURIScheme, "custom-player-scheme://")
            ->addTo(layout);
    }

    {
        auto *form = new QFormLayout;
        layout.addTitle("Watch");
        layout.addDescription(
            "The Watch window plays up to four streams with their chats, "
            "using libmpv. On Windows, put libmpv-2.dll next to "
            "chatterino.exe. Streams load through the proxies below (the same "
            "ones Xtra uses), in order, falling back to the next one when a "
            "proxy fails.");

        {
            layout.addDescription(
                "Log in for ad-free subs: channels you're subbed to play "
                "straight from Twitch, logged in as you (no ads, no proxy). "
                "Everything else keeps using the proxies. The login is kept "
                "in Chatterino's settings file and is never sent to a proxy.");
            auto *row = new QHBoxLayout;
            auto *who = new QLabel;
            auto *loginButton = new QPushButton;
            auto *logoutButton = new QPushButton("Log out");
            auto refresh = [who, loginButton, logoutButton] {
                const bool in = watch::hasWatchLogin();
                who->setText(in ? QStringLiteral("Logged in as %1")
                                      .arg(watch::watchUser())
                                : QStringLiteral("Not logged in"));
                loginButton->setText(in ? "Log in again…"
                                        : "Log in for ad-free subs…");
                logoutButton->setVisible(in);
            };
            refresh();
            QObject::connect(
                loginButton, &QPushButton::clicked, loginButton,
                [loginButton, refresh] {
                    watch::WatchLoginDialog dialog(loginButton->window());
                    dialog.exec();
                    refresh();
                });
            QObject::connect(logoutButton, &QPushButton::clicked, logoutButton,
                             [refresh] {
                                 watch::logoutWatch();
                                 refresh();
                             });
            row->addWidget(who, 1);
            row->addWidget(loginButton);
            row->addWidget(logoutButton);
            layout.addLayout(row);
        }

        layout.addLayout(form);
        {
            // What a click in the Following tab opens.
            auto *combo = new QComboBox;
            for (auto l : watch::allLayouts())
            {
                combo->addItem(
                    QIcon(watch::layoutIcon(l, {20, 20}, true,
                                            combo->devicePixelRatioF())),
                    watch::layoutName(l), static_cast<int>(l));
            }
            combo->setCurrentIndex(
                std::max(0, combo->findData(s.watchDefaultLayout.getValue())));
            combo->setToolTip(
                "Clicking a stream in the Following tab opens a new Watch "
                "window in this layout. With 2 or more streams it asks which "
                "position; the others open empty with a + to add a stream.");
            QObject::connect(combo, &QComboBox::currentIndexChanged, combo,
                             [combo](int /*index*/) {
                                 getSettings()->watchDefaultLayout =
                                     combo->currentData().toInt();
                             });
            form->addRow("Default layout", combo);
        }
        SettingWidget::lineEdit("libmpv path", s.watchLibmpvPath,
                                "leave empty to search next to chatterino")
            ->addTo(layout, form);
        SettingWidget::lineEdit("Hardware decoding", s.watchHwdec, "auto-safe")
            ->setTooltip("mpv's hwdec option: auto-safe, d3d11va, nvdec, no, …")
            ->addTo(layout, form);
        SettingWidget::lineEdit("Supported codecs", s.watchSupportedCodecs,
                                "h265,h264")
            ->setTooltip("Sent to Twitch; add av1 if your GPU decodes it")
            ->addTo(layout, form);
        SettingWidget::intInput(
            "Proxy timeout", s.watchProxyTimeoutMs,
            {.min = 500, .max = 30000, .singleStep = 500, .suffix = " ms"})
            ->addTo(layout, form);

        SettingWidget::checkbox("Start near the live edge (lower latency)",
                                s.watchLowLatency)
            ->addTo(layout);
        SettingWidget::checkbox("Use custom playlist proxies",
                                s.watchUseCustomProxies)
            ->addTo(layout);

        auto addListEditor = [&](QStringSetting &setting,
                                 const QString &description) {
            layout.addDescription(description);
            auto *edit = new QPlainTextEdit;
            edit->setPlainText(setting.getValue());
            edit->setMinimumHeight(140);
            QObject::connect(edit, &QPlainTextEdit::textChanged, edit,
                             [edit, &setting] {
                                 setting.setValue(edit->toPlainText());
                             });
            layout.addWidget(edit);
        };

        addListEditor(
            s.watchCustomProxies,
            "Playlist proxies, one per line. $channel is replaced with the "
            "channel name. Start a line with # to disable it; end it with "
            "\" noparams\" to stop the playlist parameters being added.");

        SettingWidget::checkbox("Use HTTP proxies", s.watchUseStreamProxies)
            ->addTo(layout);
        addListEditor(
            s.watchStreamProxies,
            "HTTP proxies, one per line: http://user:pass@host:port followed "
            "by "
            "what to send through it, e.g. \"token,master,media\". \"media\" "
            "makes mpv use the proxy for the whole stream.");

        SettingWidget::checkbox(
            "Fall back to loading directly from Twitch if every proxy fails",
            s.watchFallbackDirect)
            ->addTo(layout);
    }

    {
        auto *form = new QFormLayout;
        layout.addTitle("Image Uploader");

        layout.addDescription(
            "You can set custom host for uploading images, like imgur.com or "
            "s-ul.eu.<br>Check " +
            formatRichNamedLink("https://chatterino.com/help/image-uploader",
                                "this guide") +
            " for help.");

        SettingWidget::checkbox("Enable image uploader", s.imageUploaderEnabled)
            ->addTo(layout);

        SettingWidget::checkbox("Ask for confirmation when uploading an image",
                                s.askOnImageUpload)
            ->addTo(layout);

        layout.addLayout(form);

        SettingWidget::lineEdit("Request URL", s.imageUploaderUrl)
            ->addTo(layout, form);

        SettingWidget::lineEdit("Form field", s.imageUploaderFormField)
            ->addTo(layout, form);

        SettingWidget::lineEdit("Extra Headers", s.imageUploaderHeaders)
            ->addTo(layout, form);

        SettingWidget::lineEdit("Image link", s.imageUploaderLink)
            ->addTo(layout, form);

        SettingWidget::lineEdit("Deletion link", s.imageUploaderDeletionLink)
            ->addTo(layout, form);

        layout.addDescription(
            "Export your current image uploader settings as JSON to share with "
            "others, or import settings from clipboard (compatible with ShareX "
            ".sxcu format).");

        auto *buttonLayout = new QHBoxLayout;

        auto *importButton = new QPushButton("Import Settings from Clipboard");
        importButton->setToolTip(
            "Import image uploader settings from clipboard JSON");
        QObject::connect(importButton, &QPushButton::clicked, [this]() {
            importImageUploaderSettings(this);
        });
        buttonLayout->addWidget(importButton);

        auto *exportButton = new QPushButton("Export Settings to Clipboard");
        exportButton->setToolTip(
            "Copy current image uploader settings to clipboard as JSON");
        QObject::connect(exportButton, &QPushButton::clicked, [this]() {
            exportImageUploaderSettings(this);
        });
        buttonLayout->addWidget(exportButton);

        buttonLayout->addStretch();
        layout.addLayout(buttonLayout);
    }

#ifdef CHATTERINO_WITH_SPELLCHECK
    {
        // auto *form = new QFormLayout;
        layout.addTitle("Spell checker (experimental)");

        layout.addDescription(
            u"Check the spelling of words in the input box of splits."
            " Chatterino does not include dictionaries - they have to "
            "be downloaded or created manually. Chatterino expects "
            "Hunspell "
            "dictionaries in " %
            formatRichNamedLink(getApp()->getPaths().dictionariesDirectory,
                                getApp()->getPaths().dictionariesDirectory) %
            u". Dictionaries are pairs of .aff (affixes) and .dic (dictionary) "
            u"files.");

        SettingWidget::checkbox("Check spelling by default",
                                s.enableSpellChecking)
            ->setTooltip("Check the spelling of words in the input box of all "
                         "splits by default.")
            ->addTo(layout);
        SettingWidget::intInput("Number of suggestions in context menu",
                                s.nSpellCheckingSuggestions,
                                {
                                    .min = -1,
                                    .max = std::numeric_limits<int>::max(),
                                })
            ->setTooltip(
                "When right-clicking any word, show this many suggestions. If "
                "this is 0, no suggestions will be shown and if it's -1, no "
                "limit is set.")
            ->addTo(layout);

        auto toItem =
            [](const DictionaryInfo &dict) -> std::pair<QString, QVariant> {
            return {
                dict.name,
                dict.path,
            };
        };
        std::vector<std::pair<QString, QVariant>> dictList{{"None", ""}};

        std::ranges::transform(
            getApp()->getSpellChecker()->getAvailableDictionaries(),
            std::back_inserter(dictList), toItem);

        if (dictList.size() > 1)
        {
            SettingWidget::dropdown("Default dictionary (requires restart)",
                                    s.spellCheckingDefaultDictionary, dictList)
                ->addTo(layout);
        }
    }
#endif

    layout.addStretch();
}

}  // namespace chatterino
