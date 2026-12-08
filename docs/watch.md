# Watch window

Watch up to four Twitch streams with their chats, in one window, using an
embedded libmpv player and the same playlist proxies as Xtra.

## Opening it

- Click **▶ Watch** in the main window's title bar (Windows), or
- right-click a channel's chat header → **Watch this channel…**

Either opens the **Watch** dialog. Pick a layout, then a channel, quality,
mute and volume for each pane, and click **Watch**. Chatterino starts with
normal chat only; no stream opens until you click Watch.

## The bars

- The Watch controls (▶ Watch…, layout name, Flip rows/side, Full screen) sit
  in the window's title bar.
- Each stream's purple bar shows the channel, 🔴 uptime, viewers, category
  and title (hover for the full title), then the playing quality and proxy.
- The chat has no header of its own; its actions are in the pane's
  **⋯ → Chat** menu: search, chatters, pop out, open in browser, moderation
  mode, reload emotes, clear, reconnect.

## Picking channels

Each pane's channel box is a dropdown you can also type into (typing
filters it; any channel name works):

1. Your main window's tabs that hold a single channel, in tab order.
2. — separator —
3. Channels you follow without such a tab (when logged in): live ones first
   (most recently started on top), then by when they last streamed.

A red dot marks live channels. "Last streamed" comes from Twitch's web
(GQL) API; if that fails the offline follows are listed A–Z.

## Layouts

| Shortcut     | Layout                                                          |
| ------------ | --------------------------------------------------------------- |
| Ctrl+1       | 1 stream, chat below                                            |
| Ctrl+Shift+1 | 1 stream, chat beside                                           |
| Ctrl+2       | 2 streams side by side, chats below                             |
| Ctrl+Shift+2 | 2 streams stacked, each with its chat beside it                 |
| Ctrl+3       | 2 side by side with chats below, plus a wide row: stream + chat |
| Ctrl+4       | 2×2, one per corner, chat below each                            |

On an LG DualUp (2560×2880) each 2×2 corner is 1280×1440: a 1280×720 video
with 720px of chat under it.

- **Flip rows** (Ctrl+F): swap the top and bottom rows (2 stacked, 3 and 4
  streams).
- **Flip side** (Ctrl+Shift+F): put the chat on the other side of the video
  (1 stream with chat beside, 2 stacked, and the wide row of 3 streams).
- Wherever chat sits beside a video, the video takes at most 3/4 of the width
  (on a DualUp: 1920px video, 640px chat).
- Pane **⋯** menu: change channel/quality, swap with another pane, chat
  position, fit video to 16:9, reload.
- All dividers can be dragged. Drag a video/chat divider all the way to the
  edge to hide that chat; drag it back, or use ⋯ → Fit video, to show it.

## Quality

- **One stream**: starts at the quality you used last time for a single
  stream, and remembers changes.
- **Two or more**: every pane starts at 720p. Lowering one in the dialog (or
  the pane's quality menu) only applies to that session.

## Audio and controls

- Click a video to give it the audio; the other panes are muted (can be
  turned off in settings).
- Mouse wheel over a video: volume. Double-click: full screen (F11).
- Ctrl+R reloads the active pane, Ctrl+M mutes it, Ctrl+N opens the dialog.

## Proxies

Settings → External tools → **Watch**.

Streams load from each source in order, moving on when one fails, like Xtra:

1. **Playlist proxies** (on by default): one URL per line, `$channel` is
   replaced with the channel name. Defaults are Xtra's luminous.dev and
   cdn-perfprod.com list (EU on, NA/SA/AS disabled with `#`).
2. **HTTP proxies** (off by default):
   `http://user:pass@host:port token,master,media`. `token` and `master`
   route the playback token / multivariant playlist through the proxy;
   `media` makes mpv use the proxy for the stream itself.
3. **Directly from Twitch** (fallback, on by default).

## libmpv

The player is libmpv, loaded at runtime. Windows builds from CI ship
`libmpv-2.dll` next to `chatterino.exe`. Elsewhere install libmpv
(e.g. `libmpv2` on Debian/Ubuntu) or set its path in settings. Without
libmpv, chat still works and the video panes explain what is missing.
