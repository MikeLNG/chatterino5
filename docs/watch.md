# Watch window

Watch up to four Twitch streams with their chats, in one window, using an
embedded libmpv player and the same playlist proxies as Xtra.

## Opening it

- Click **▶ Watch** in the main window's title bar (Windows), or
- right-click a channel's chat header → **Watch this channel…**

Either opens the **Watch** dialog. Pick a layout, then a channel, quality,
mute and volume for each pane, and click **Watch**. Chatterino starts with
normal chat only; no stream opens until you click Watch.

You can also start from the **Following** tab (below). Every click there
opens a **new** Watch window, so several can be open at once. The **▦
layout** button, Ctrl+N and **Add to Watch…** act on the Watch window you used last.

Starting a stream (from the Watch dialog or the Following tab) minimises the
main Chatterino window, so it doesn't sit half-visible behind the video. Closing
the last Watch window brings it back from the taskbar at its normal size,
without taking focus.

**Pinning to the taskbar:** pin `chatterino.exe` itself and extract each new
build over the same folder. The open window then shares the pinned button.
(Windows pop-up live notifications, if turned on, re-tag the window once the
first one shows, which can split the button again for that session.)

Each Watch window has its **own taskbar button** (not grouped with the main
window), so one click minimises or restores it. These buttons can't be
pinned; they go away when the Watch window closes.

## Following tab

The first tab of the main window is **Following**: the channels you follow
that are live, as thumbnail cards (uptime, viewers, avatar, name, title,
category), favourites first, then by most viewers. It can't be closed, renamed, moved or popped
out, and it isn't saved with your tabs. It refreshes every minute while it's
on screen; **⟳ Refresh** does it now. It needs Chatterino to be logged in to
Twitch.

The cards sit on the same near-black as chat, under a slightly lighter
header strip, so the page doesn't look like a separate window.

- **Click a card**: opens a new Watch window in your **default layout**.
  With 2 or more streams it first asks which position the stream goes in;
  the other positions open empty with a big **+**.
- **+ on an empty pane**: pick one of your live follows, or type any channel
  (a twitch.tv link works too).
- **Right-click a card**:
  - **Queue…**: pick a layout (side by side, stacked, 3, 4 …) and click the
    position for this stream. Clicking a filled position swaps the two;
    switching to a smaller layout drops streams that don't fit.
  - **Watch in… ▸**: open it now in another layout.
  - **Open chat in a new tab**, **Add to Watch…** (adds it to the Watch
    window you used last), **Open in browser**.
- **Queue bar**: appears at the top once something is queued, with the
  layout, the queued streams (× removes one), **Clear** and **▶ Watch**.
  Queued cards show their position (1, 2, 3 …). **▶ Watch** opens the Watch
  dialog filled in from the queue, so you can set quality, mute and volume,
  then opens a new window and empties the queue.
- In a Watch window, **▸ Watch** in each stream's purple bar lists the same
  live follows (see below).

**Favourites** (like Xtra5s): right-click a card → **★ Favourite**. Live
favourites get their own **★ Favourites** section at the top, with a gold ★
on their cards; everyone else follows under **Everyone else**. Both are
sorted by most viewers. Right-click → **☆ Unfavourite** removes one, or edit
the list in Settings → Chatterino5.

Chatterino opens on the Following tab (turn off in Settings → Chatterino5).

**Default layout**: Settings → Chatterino5 → *Default layout*,
or tick **Make this layout my default** in the Watch dialog. It starts as
1 stream with chat below.

Chatterino's own **Followed channels** list (the popup with search and
offline channels) is still there; the Following tab is the thumbnail view
for jumping into streams.

## Settings

Everything Chatterino5 adds is on its own **Chatterino5** page in Settings:
Following tab, Watch window, ad-free subs, player (libmpv), proxies and
colours. The rest of the settings are plain Chatterino.

## The bars

- The Watch controls (▦ layout, Flip rows/side, Colours, Full screen) sit
  in the window's title bar. **▦ layout** shows the current layout (e.g.
  "▦ 1 stream · chat beside"); click it (or Ctrl+N) to open the Watch
  dialog and change the layout and streams.
- Each stream's purple bar shows, left to right: ⏱ delay, 🔴 uptime,
  viewers, the **channel**, the category, **▸ Watch**, ⇣ data downloaded,
  **Source ▾** (quality), then the playing quality and proxy, ⚑ and ⋯.
  Faint lines separate the items.
- **▸ Watch**: hover it to see your live follows (favourites first, then
  by viewers) with thumbnails, viewers, category and title. Hovering
  asks Twitch for the list again ("updating…" shows meanwhile), and a
  channel the player has found offline is left out, since Twitch's list
  takes a few minutes to drop a stream that ended. Click one to
  play it in **this** position, keeping its quality and volume; the chat
  switches too. The channel already playing is marked. Moving the mouse
  away closes it; clicking ▸ Watch keeps it open until you click elsewhere
  (or press Esc). The box at the bottom finds any channel (a twitch.tv link
  works); Enter plays the first result.
- ⇣ counts the video and audio each pane has downloaded since its Watch
  window opened (kept across channel changes and reloads); MB switches to
  GB above 1,000 MB. Hover it for the current speed and the stream's
  bitrate. The title bar shows the total for all panes, and diagnostics
  logs include it. It is an estimate: mpv's download speed added up every
  second.
- Under each video is a dark grey player bar: ⏸/▶ and ⟳ reload on the
  left; 🔊 mute, volume and ⛶ full screen on the right.
- The stream title is off by
  default (Settings → Chatterino5 → *Show the stream title*); hovering the
  bar shows it either way.
- The chat has no header of its own; its actions are in the pane's
  **⋯ → Chat** menu: search, chatters, pop out, open in browser, moderation
  mode, reload emotes, clear, reconnect.

## Picking channels

The Watch… dialog shows streams as thumbnails:

- **Live now**: the channels you follow that are live (favourites first,
  then most viewers), with preview, game and viewer count. Refreshes every
  minute while the dialog is open.
- **Other channels**: type a name and Twitch's channel search suggests
  matches as you type (live first, then offline with their profile
  picture). The name exactly as typed is offered too ("AS TYPED"), so any
  channel works even if search fails. Enter puts the first match in a
  position; pasted `twitch.tv/name` links work.

The layout pictures at the top are where streams go: each picture's video
boxes are its positions, and every position has its own colour (1 purple,
2 teal, 3 orange, 4 pink). The chosen layout shows its streams in colour;
the others stay grey.

- Click a stream, then a box in any layout picture: the stream goes in
  that position and that layout is chosen. (Clicking a box with no stream
  picked just chooses that layout.) A stream already placed elsewhere
  swaps with whoever is in the target box.
- Double-click a stream to fill the next empty box.
- To take a stream out: hover its box and press the red ✕, right-click the
  box, or press the ✕ on its thumbnail.
- A placed stream's thumbnail gets a border and number in its position's
  colour; a stream waiting for a box has a dashed white outline.
- Under every thumbnail: quality, mute and volume, greyed out until that
  stream is in a position.
- Switching layouts keeps streams by position number; ones in positions the
  new layout doesn't have drop out of it.

The ＋ / replace dialog on a pane has no layout pictures: click a stream to
choose it, then Watch.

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

Each layout remembers how you last used it: the window's size, position and
maximised state, Flip rows / Flip side, the dividers between streams and
every video/chat divider. Switching to a layout (or opening a Watch window
in it) brings that back; a layout you haven't used yet keeps the current
window. The video/chat divider also comes back when the window is closed
and a stream is opened again. Full screen isn't remembered, and a window snapped with Windows
Snap comes back at the same place and size but no longer counts as snapped.

- **Flip rows** (Ctrl+F): swap the top and bottom rows (2 stacked, 3 and 4
  streams). For 3 streams you can also choose it in the Watch dialog: **⇅**
  in the corner of the selected 3-stream picture puts the wide stream on top.
- **Flip side** (Ctrl+Shift+F): put the chat on the other side of the video
  (1 stream with chat beside, 2 stacked, and the wide row of 3 streams).
- Wherever chat sits beside a video, the video takes at most 3/4 of the width
  (on a DualUp: 1920px video, 640px chat).
- Pane **⋯** menu: change channel/quality, swap with another pane, chat
  position, fit video to 16:9, reload.
- Right-click a video for the same menu with ⏸ Pause, ⏱ Jump to live,
  🔇 Mute and ⟳ Reload on top.
- All dividers can be dragged. The dividers between streams have a visible
  line (purple while hovered); double-click one to put it back where the
  layout has it (equal shares). Drag a video/chat divider all the way to the
  edge to hide that chat; drag it back, or use ⋯ → Fit video, to show it.
- A video/chat divider snaps (turns purple) when its chat gets within 12 px
  of another stream's chat size (chats on the same kind of side) or of its
  own 16:9 fit. Drag it with the **right** mouse button, or hold Shift, to
  move it freely without snapping. Double-click it to make that video
  exactly 16:9 by changing the window's height (the chat and the window's
  width stay the same); when the window is maximised or full screen it
  moves the divider instead.
- When the chat is on the right, the title bar's buttons stop where the
  video ends, so they never sit above the chat.
- Resizing the window re-fits the videos to 16:9, except dividers you've
  dragged: a chat keeps its size (the video takes the difference) and a
  divider between streams keeps its proportions. Changing the layout, ⋯ →
  Fit video, or a double-click on the divider fits again.

## Quality

- **One stream**: starts at the quality you used last time for a single
  stream, and remembers changes.
- **Two or more**: every pane starts at 720p. Lowering one in the dialog (or
  the pane's quality menu) only applies to that session.

## Audio and controls

- Moving the mouse over a video shows a faint round ⏸ in the middle; it
  goes solid within about 120 px of the middle, where the cursor becomes a
  hand. A click **anywhere in that ring** pauses (instantly), and it stays
  as ▶ while paused. It fades out when the mouse rests. A click outside the
  ring doesn't pause. It has a white outline and a soft shadow so it shows
  up on busy video.
  Playing jumps back to live (it doesn't resume where you paused). The chat keeps
  scrolling while paused. ⏸ in the player bar does the same. Jumping back
  is instant (no reload): mpv keeps downloading while paused, so it skips to
  the newest part. After a very long pause (the buffer holds about a minute
  at 1080p) or a dropped connection it reopens the stream instead.
- **⏱ delay button**, first in the bar: your delay to the streamer in
  seconds (e.g. `⏱ 4.82s`, updated four times a second), like Twitch's
  "Latency to broadcaster". It's an estimate from the timestamps Twitch puts
  on the video, good to a few tenths of a second; `⏱ …` means it's still
  measuring. Grey when you're at live;
  orange once you're 3s or more behind (after pausing or buffering). Click
  it to jump to live, instantly. Hover for the breakdown. It never speeds
  playback up to catch up.
- **Captions** (closed captions the streamer sends) are hidden by default.
  When a stream has them, a **CC** button appears left of 🔊 in the player
  bar; it turns purple while they're on. They show like on Twitch: bottom
  centre, white on a see-through dark box. On only for that stream: a
  different channel in the pane starts with them off. Subtitles that are
  part of the game or the picture itself can't be turned off.
- Streams play about **4 s behind** the newest video (a safe buffer), and
  jumping to live or un-pausing goes back to that point, not the very
  edge, so they don't stutter. If one still stutters, that stream keeps 2 s
  more from then on (up to 8 s).
- **Chatter name size**: Settings → Chatterino5 → Chat → *Chatter name
  size* sets the name at the start of each message in Watch chats to its
  own point size (0 = same as the chat font). Message text and @mentions
  keep the normal size; other Chatterino chats aren't affected.
- **Chat is synced to the video** (on by default): other people's messages
  wait for that pane's ⏱ delay, so reactions show up when you see the
  moment. A small "chat −4.8s" tag on the chat shows it's on. Your own
  messages, and system / moderation messages, show at once. Toggle per pane
  in ⋯ → Chat → *Sync chat to the video*, or the default in Settings →
  Chatterino5.
- While paused the ⏱ stops counting and pulses
  **⏸ Paused** instead; clicking it plays (at live).
- Double-click: full screen (F11). Sound only changes with the mute button,
  the volume slider or the mouse wheel over a video. Clicking a volume
  slider jumps it straight to that spot. Muting moves the slider to 0 and
  unmuting brings your level back; dragging (or scrolling) down to 0 mutes,
  and unmuting then restores the level from before the drag.
- Ctrl+R reloads the last clicked pane, Ctrl+M mutes it, Ctrl+N opens the
  dialog.

## Colours (user colour groups)

**🎨 Colours** in the Watch title bar (also 🎨 in the main window's title bar,
and Settings → Chatterino5 → Open Colours…) opens a panel that stays open beside the
chat, like Xtra5s's "Chat colors".

**Users tab**
- **Groups** are folders with a colour. Everyone in a group uses its colour,
  and its Flash taskbar / Play sound / Show in mentions settings (right-click
  the group; all off by default). Changing the group colour recolours all of
  them, live in chat while you pick.
- **Ungrouped** users have their own colour (these are Chatterino's ordinary
  user highlights, so they also show in Settings → Highlights).
- A user is in one place at a time. Giving a group member their own colour
  asks "<name> will be moved to Ungrouped". Moving them into a group makes
  them use its colour again.
- Click a colour circle to change it. Right-click for Rename, Move to…,
  Remove; on a group: Rename, Set as default group, Delete (keeping its users
  as Ungrouped, or removing them too). Double-click a name to rename.
- **Default group**: Alt+click a name in chat, right-click a message → "Add
  <name> to <group>", or use the button in their user card. Doing it again
  takes them out. Someone in another group (or ungrouped) moves to it.
- Adding someone colours their messages from then on; colour changes also
  recolour messages already in chat.

**Special messages tab**: colours (and on/off) for subs, announcements, watch
streaks, first-time chatters, channel point rewards and mentions of you, plus
**cheers** (with a minimum number of bits) and **bot messages** (a built-in
list of common bots, editable, with a reset).

Which colour wins: cheers first, then your groups and your own user
highlights, then everything else (badges such as Moderator, mentions, subs,
first-time chatters, …), and bots last. Only the colour is decided this way:
a mention still flashes the taskbar or plays its sound.

A **preview** at the bottom of the panel shows the selected group or user's
colour between two normal messages, on your chat background with your chat
font, and follows the colour picker as you drag.

## Proxies

Settings → **Chatterino5** → Proxies, or click the proxy name
(`1080p · via eu.luminous.dev`) in a pane's purple bar.

Both proxy lists are tables: tick **On** to use a proxy, double-click to edit
it, **+ Add** / **Remove**, and **↑ / ↓** to change the order they're tried.
The **Status** column shows each one live:

- `✓ 180 ms`: works (time to load a stream through it).
- `✗ timeout` (or another error): broken right now.
- `? says the channel is offline`: answered, but thinks the test channel
  isn't live.
- `▶ in use (a_seagull)`: a Watch pane is playing through it now.

Proxies are tested when the page opens, every minute while it stays open,
and on **⟳ Check now**, with a live channel: one you're watching, otherwise
your live follow with the most viewers. Off proxies are tested too, so you
can see whether one is worth turning on.

Streams load from each source in order, moving on when one fails, like Xtra:

1. **Playlist proxies** (on by default): `$channel` is replaced with the
   channel name. Defaults are Xtra's luminous.dev and cdn-perfprod.com list
   (EU on, NA/SA/AS off).
2. **HTTP proxies** (off by default):
   `http://user:pass@host:port token,master,media`. `token` and `master`
   route the playback token / multivariant playlist through the proxy;
   `media` makes mpv use the proxy for the stream itself.
3. **Directly from Twitch** (fallback, on by default).

### Ads that get through

The proxies stop most ads, but Twitch can still put ads into a stream
partway through. Like Xtra, each pane reads the stream's playlist every 2 s
for Twitch's ad markers (segments titled Amazon / Adform / DCM, or a
stitched-ad date range). Settings → Chatterino5 → **Ads**:

- **Video swap** (on): while an ad plays, the pane plays a backup copy of the
  stream, asked for as another Twitch player, straight from Twitch. The bar
  shows `Ad · playing backup android/autoplay`. It goes back a few seconds
  after the ad ends (once it has played out at your delay), or after 3
  minutes at most. Backup players are tried top to bottom (Xtra's list:
  `android autoplay` on, `web embed` and `web popout` off); one that has ads
  too is skipped. Unlike Xtra, this also works while a playlist proxy is on.
- **Hide the video and mute during ads** (on): if no backup is ad-free (or
  video swap is off), the video is covered with "Ad break" (with a countdown
  when Twitch says how long) and muted until it's over (and has played out
  at your delay; at most 30 s after Twitch's playlist says it's over). It also says which
  source the stream was on (`via eu.luminous.dev`, `via direct`, …).

Channels you're subbed to (with the ad-free login) aren't checked.

To find out why an ad got through, turn on **⋯ → Record diagnostics** before
it happens. The log then shows which source the stream started on and where
its playlist comes from, the exact marker that counted as an ad, each backup
tried and why it was skipped (its own ad marker, or the error), and whether
the stream was hidden. It also records:

- the ad settings and sources when recording starts;
- for every stream request, why it was made, the source, the playlist host and
  the playback token's ad flags (`show_ads`, `server_ads`, `subscriber`, …);
- Twitch's server info for the stream (country, cluster, node, …);
- each ad marker as it first appears, with all its attributes and how many
  seconds after the newest segment it starts (early warning);
- changes in stream breaks (DISCONTINUITY) and prefetch segments;
- the quality and seconds since opening when an ad starts, and how fast each
  backup's playlist answered.

The log never contains your IP address, login token, user or device IDs or
token signatures. The streamer's own ad breaks (shown by Xtra5s) can't be
recorded here: Chatterino has no Twitch live-events connection for them.

### Ad log (always on)

Every pane also keeps an ad log per channel, on by default: Settings →
Chatterino5 → Ads → **Keep an ad log for each channel (last 7 days)**. Each
channel gets one file, `Watch ad logs\<channel>.txt` in Chatterino's settings
folder (**⋯ → Open ad logs folder**). Each time you watch the channel, lines
are added to the end of its file; lines older than 7 days are dropped when
the channel is opened again, and files of channels not watched for 7 days
are deleted.

Xtra5s writes the same lines (tagged `X5s` instead of `C5`) to
`Download/Xtra5s ad logs/<channel>.txt` on the phone, so the two files can be
put side by side. A session looks like this:

```
2026-12-18 14:00:01.204  C5   === Opened sugarfree · Chatterino5 852dc3a · Windows 11 Version 24H2
2026-12-18 14:00:01.205  C5   Ad settings: player=web/site · hide ads=on · video swap=on (1 backup) · sources: eu.luminous.dev, as.luminous.dev, direct
2026-12-18 14:00:01.873  C5   Stream request (opening): via eu.luminous.dev · quality 1080p · playlist from euc13.playlist.ttvnw.net
2026-12-18 14:00:01.873  C5   Token: not in the playlist address (proxy)
2026-12-18 14:00:01.873  C5   Twitch info: NODE=… · CLUSTER=… · …
2026-12-18 14:20:31.002  C5   Ad marker appeared (starts 4.0 s after the newest segment): ID=stitched-ad-… CLASS=twitch-stitched-ad START=14:20:35.000 LENGTH=30.000s X-TV-TWITCH-AD-…
2026-12-18 14:20:37.010  C5   Ad break started: via eu.luminous.dev · playlist from euc13.playlist.ttvnw.net · segment at 14:20:35.000 is inside ID=stitched-ad-…
2026-12-18 14:20:37.500  C5   Backup video swap android/autoplay: has ads too (segment title "Amazon|…")
2026-12-18 14:20:37.501  C5   No ad-free backup
2026-12-18 14:20:37.501  C5   Hiding the stream until the ad is over
2026-12-18 14:21:07.100  C5   Ad break over (30 s) · showing the stream in 6 s
2026-12-18 14:21:13.200  C5   Showing the stream again
2026-12-18 14:45:00.000  C5   === Closed sugarfree after 0:44:59 · 1 ad break · ads 30 s (on a backup 0 s · hidden 30 s · shown 0 s)
```

Stream requests say why they were made: opening, reload, back online,
reconnect after the stream ended, previous source failed, logged in,
subscribed, play after pause. Failed sources, playback errors, quality
changes and the channel going offline are logged too. The same privacy rules
as diagnostics apply: no IP address, login, user or device IDs or token
signatures. Diagnostics recordings (below) use the same wording for these
lines.

### Ad-free subs

Click **Log in for ad-free subs…** in the Watch settings. A code appears and
twitch.tv/activate opens; enter the code and approve (the same "login with
code" Xtra uses). The login is kept in Chatterino's settings file.

Once logged in, channels you're subbed to play straight from Twitch as you,
with no ads and no proxy. Sub status is read from your chat badges when a
pane's chat joins, and remembered; the stream switches over by itself the
first time it notices. Channels you aren't subbed to keep using the proxies.
The login is only ever sent to Twitch, never to a proxy. Log out from the same
place.

If you're subbed to a channel but haven't logged in, its purple bar shows a
yellow **Sub · log in for no ads**; click it to log in. Once you have, every
pane on a subbed channel switches to the ad-free stream by itself.

## Crash reports

If Chatterino crashes, a crash report (a `.dmp` file) is saved to
`%APPDATA%\Chatterino2\Crashes\reports`. It's never uploaded. The next time
Chatterino starts, a window says it crashed and links that folder. To get a
crash looked at, send the newest `.dmp`. It's a snapshot of Chatterino's
memory, so it can include your Twitch logins and recent chat; logging out and
in again afterwards replaces the logins. Each Watch preview release also has
`chatterino.pdb.7z`, the debug symbols that turn a report into the exact
place in the code.

## libmpv

The player is libmpv, loaded at runtime. Windows builds from CI ship
`libmpv-2.dll` next to `chatterino.exe`. Elsewhere install libmpv
(e.g. `libmpv2` on Debian/Ubuntu) or set its path in settings. Without
libmpv, chat still works and the video panes explain what is missing.

A pane only gets its video surface once it is on screen. When a stream
starts before that (e.g. a new pane in a bigger layout) or the surface is
recreated (layout changes), mpv's video is switched back on as soon as the
surface exists, so the pane never stays black with only sound playing.

## Diagnostics (stutters)

- **⋯ → Record diagnostics** starts a log for that pane (● REC shows in its
  purple bar); click it again to stop, and File Explorer opens with the
  log highlighted (also when you close the pane or the Watch window, not
  when Chatterino quits). **⋯ → Open diagnostics folder**
  opens the logs (`Watch diagnostics` in Chatterino's settings folder).
- Each second: buffer ahead, download speed, stream bitrate, frames shown
  vs the stream's fps, dropped frames (decoder / display), late frames,
  A/V sync, hardware decoder, the app's CPU share, the quality and proxy,
  and how long the last playlist check took. Plus a line for each event:
  buffering, reloads, jumps to live, quality changes, proxy fallbacks,
  mpv's own warnings, and "UI stalled N ms" when the app froze.
- **⚑** (next to ⋯, only active while recording) writes MARK into the log:
  click it when you see a stutter.
