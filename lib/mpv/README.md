# libmpv headers

Vendored public headers of [libmpv](https://github.com/mpv-player/mpv)
(`client.h`, `render.h`, `render_gl.h`), ISC licensed (see the header of each
file).

Only the headers are vendored. The Watch window loads the libmpv shared
library at runtime (`libmpv-2.dll` on Windows, `libmpv.so.2` on Linux,
`libmpv.2.dylib` on macOS), so Chatterino builds and runs without libmpv;
the video panes then show an explanation instead of a player.
