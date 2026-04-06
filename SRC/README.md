# NOSgem

A full-screen Gemini protocol browser for MS-DOS, built with OpenWatcom C, WolfSSL, and mTCP.

NOSgem connects to Gemini capsules over TLS 1.2, renders gemtext in an 80x25 full-screen viewer with arrow-key scrolling, and manages certificate trust using TOFU (Trust On First Use). It runs on real DOS hardware and virtual machines.

---

## Features

- Full TLS 1.2 over mTCP (WolfSSL, custom DOS I/O callbacks)
- TOFU certificate trust store (`C:\NOSGEM\KNOWN.TXT`)
- Full-screen gemtext renderer — 23 lines of content, separator, status bar
- Arrow key / Page Up / Page Down scrolling
- Follow links by number
- Navigation history (back)
- Bookmarks (`C:\NOSGEM\BOOKMARKS.GEM`)
- Configurable home page (`C:\NOSGEM\HOMEPAGE.GEM`)
- Redirect following (status 30x)
- Input prompt handling (status 10x)

---

## Requirements

### Build host (Linux)
- OpenWatcom 2.0 at `~/dos/tools/WATCOM/`
- GNU make

### DOS target
- MS-DOS 5.0 or later (tested on MS-DOS 6.22)
- Packet driver for the network card
- mTCP configured with DHCP or static IP (`MTCPCFG` environment variable set)
- ~400KB free conventional memory

> **Note:** NOS-DOS (QEMU) has only ~289KB free conventional memory after mTCP loads — not enough for this EXE. This will be resolved in a future release by switching to a DOS extender (DOS/4GW + Watt-32).

---

## Building

```bash
# Set up OpenWatcom environment (once per shell session)
export WATCOM=~/dos/tools/WATCOM
export PATH=$WATCOM/binl64:$PATH
export INCLUDE=$WATCOM/h

cd SRC

# Full clean rebuild (required after changing user_settings.h)
make clean && make

# Rebuild app only (WolfSSL lib unchanged)
make

# Build WolfSSL library only
make wolfssl

# Build TLS integration test (Phase 2 diagnostic)
make tlstest
```

> Use **GNU make**, not wmake.

---

## Installation on DOS

Transfer files to the DOS machine (HTTP is simplest with mTCP's HTGET):

```
MD C:\NOSGEM
HTGET -o C:\NOSGEM\NOSGEM.EXE http://<host>:8080/NOSGEM.EXE
HTGET -o C:\NOSGEM\NOSGEM.CFG http://<host>:8080/NOSGEM.CFG
HTGET -o C:\NOSGEM\HOMEPAGE.GEM http://<host>:8080/HOMEPAGE.GEM
```

Or copy from a shared drive / floppy as available.

Run:

```
C:\NOSGEM\NOSGEM.EXE
```

---

## Configuration

`C:\NOSGEM\NOSGEM.CFG` — plain text, one `KEY=VALUE` per line:

```
# NOSgem configuration
HOME=gemini://geminiprotocol.net/
PAGE_LINES=24
MAX_BODY=524288
```

| Key | Default | Description |
|-----|---------|-------------|
| `HOME` | `gemini://geminiprotocol.net/` | URL loaded on startup and when pressing `h` |
| `PAGE_LINES` | `24` | Lines per screen for fallback paging |
| `MAX_BODY` | `524288` | Maximum response body size in bytes (512KB) |

---

## Key Bindings

| Key | Action |
|-----|--------|
| Arrow Up / Down | Scroll one line |
| Page Up / Down | Scroll one screen |
| Home / End | Jump to top / bottom of page |
| `1`–`9` then Enter | Follow link by number |
| Backspace | Cancel number entry |
| `u` | Enter a URL to navigate to |
| `b` | Go back (history stack) |
| `r` | Reload current page |
| `a` | Bookmark current page |
| `q` | Quit |

---

## File Layout

```
SRC/
  Makefile              GNU make build system
  user_settings.h       WolfSSL compile-time configuration
  CLAUDE.md             Build notes and phase status for Claude Code
  README.md             This file
  src/
    main.cpp            Entry point, browser loop
    gemini.c/h          Gemini protocol (request, redirect, TOFU flow)
    url.c/h             URL parsing and resolution
    gemtext.c/h         Gemtext line parser
    render.c/h          Gemtext renderer (stdout and page buffer modes)
    viewer.c/h          Full-screen scrolling viewer (INT 10h, conio)
    tls_io.cpp/h        WolfSSL <-> mTCP bridge
    entropy.c/h         DOS RNG (BIOS tick + PIT counter)
    tofu.c/h            TOFU certificate trust store
    nav.c/h             Navigation history stack
    ui.c/h              Input helpers
    config.c/h          Config file loader
    bookmarks.c/h       Bookmark file management
    tlstest.cpp         Phase 2 TLS integration test (standalone)
  cfg/
    NOSGEM.CFG          Default configuration
    HOMEPAGE.GEM        Default home page (gemtext)
    BOOKMARKS.GEM       Default bookmarks (gemtext)
  lib/
    wolfssl/            WolfSSL source tree (TLS 1.2)
    mtcp/               mTCP source tree (DOS TCP/IP stack)
    dos-compat/         DOS compatibility shims
```

---

## Known Issues

- `End: heap is corrupted!` on exit — WolfSSL teardown in 16-bit DOS mode. Does not affect TLS sessions or data. Deferred to Phase 7.
- Status 60 (client certificate required) — displays a message but does not support client certificates.

---

## License

NOSgem source (`src/`) is released under the MIT License.

Third-party libraries retain their own licenses:
- **WolfSSL** — GPLv2 (or commercial)
- **mTCP** — See `lib/mtcp/` for Michael Brutman's license terms
