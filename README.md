# BoltGet Downloader — 3SVerse Download Accelerator for Windows

**BoltGet** is a free and open multi-segment download accelerator for Windows 10/11.
It moves files over HTTP(S) with up to 32 parallel connections, keeps per-download
state so nothing is lost when you pause or close the app, and integrates with every
major browser — **silently**: the browser hands the file to BoltGet and BoltGet
takes it from there, with no extra dialogs.

> BoltGet is an independent, clean-room implementation — it contains no code,
> assets or resources from any other download manager. MIT licensed.

---

**BoltGet** is part of the [3SVerse](https://3sverse.com) suite — software, systems & operations for wireless dealers and beyond. More free tools at [3sverse.com](https://3sverse.com).

![brand](https://img.shields.io/badge/3SVerse-BoltGet-6ee7ef)

---

## New in 1.4 — BoltGet Downloader

- **New name and icon.** GrabStorm is now **BoltGet Downloader**. Settings, queue and
  half-finished downloads move over automatically the first time 1.4 starts.
- **32 connections by default** (adjustable 1–32), with a live **connection map** in the
  details panel: each connection's downloaded span is drawn as it fills.
- **Resizable window** with a category sidebar (All / Unfinished / Finished / Queued /
  Compressed / Documents / Music / Programs / Video / Other) and a dark or light theme.
- **Streams.** HLS (`.m3u8`) playlists download segment by segment in parallel, including
  AES-128 encrypted streams, and are joined into one file (remuxed to `.mp4` when
  `ffmpeg` is on PATH). Segments already on disk are skipped on resume.
- **Page video / sites without a download button.** Send a page link (or click *Grab this
  page's video*) and BoltGet resolves the video with the optional **video helper**
  (yt-dlp, downloaded from its official release and SHA-256 verified on first use —
  *Options › Install video helper*). It handles YouTube and many other sites, including
  age-gated ones (your browser cookies are passed along). DASH (`.mpd`) links go through
  the helper too.
- **Browser extension:** a hover **BoltGet** button on every video (it works through player
  overlays and right-click blocks), a toolbar popup that lists every video and audio
  stream detected on the tab (badge count), and context menus: *Download with BoltGet*,
  *Download this video*, *Grab this page's video*, *Download selected links*, *Download all
  links*.
- **Install the extension from the app:** *Options › Install in all browsers* writes the
  policy for every detected browser (Chrome, Edge, Brave, Vivaldi, Opera, Yandex,
  Chromium). On home PCs Chrome and Edge ignore off-store policy installs, so
  *Load unpacked…* opens each browser's extensions page and copies the extension folder
  path to the clipboard.
- **Speed limiter**, **scheduler** (start the queue at HH:MM), **when-done action**
  (exit / sleep / shut down after the queue finishes) and **batch URLs**
  (`https://host/img[01-50].jpg` adds 50 downloads).

**Not supported:** DRM-protected services (Netflix, Prime Video, Disney+, Hotstar,
Spotify and similar). Their streams are encrypted with Widevine/PlayReady/FairPlay.
Decrypting them breaks anti-circumvention law (DMCA §1201 and its equivalents) and the
services' terms. BoltGet reports these streams as DRM-protected and stops.

## What BoltGet does

| Feature | Details |
|---|---|
| Multi-segment acceleration | Files split across up to **32 parallel HTTP range connections**; a finished connection dynamically steals the tail of the largest remaining segment, so slow segments never stall the whole download |
| Resume & pause | Every download keeps an atomic `.gstmeta` checkpoint with segment positions; pause, stop, close the app, even reboot — the queue is restored and range-capable downloads continue exactly where they left off (validated against URL, ETag / Last-Modified and size) |
| Queue | Restart-safe unlimited list with a configurable number of **max active downloads** (1–10); queued items start automatically as slots free up |
| Retry with backoff | Broken connections reconnect at the exact byte position (up to 8 attempts with growing delays) |
| Unknown-size streaming | Servers without range support are handled with a single robust stream, still fully resumable across restarts |
| Clipboard monitor | Copy a link to an installer/archive/media file and BoltGet opens the grab dialog for you (on/off in Options) |
| Browser integration | The bundled **BoltGet Downloader extension** extension adds a right-click *Download with BoltGet* action and auto-captures direct file links; Setup can auto-install it into every Chromium browser and Firefox via per-user policies |
| **Silent capture bridge** | The desktop app runs a token-authenticated HTTP bridge on `127.0.0.1`. The pinned official Chrome/Chromium extension pairs with it automatically, then POSTs captures directly into the queue. No protocol dialogs, no tab flash, nothing to click. The bridge is loopback-only, DNS-rebinding shielded and can be disabled in Options |
| **Download takeover** | When a browser starts downloading a capturable file type (installers, archives, media, documents…), the extension cancels the browser's slow single-stream fetch and re-routes it into BoltGet's segmented engine. Optionally intercept *every* download |
| **Video panel & sniffing** | A small gradient **BoltGet pill** appears next to `<video>`/`<audio>` players; media requests (mp4/mkv/webm/m3u8-style streams) are sniffed in the background so the best candidate is one click away |
| Cookies & referrer preserved | Captures carry the page referrer and the site's cookies into every probe and segment request, so authenticated downloads work. Session cookies stay in memory and are never written to the queue file |
| `boltget://` protocol | Any app or web page can hand a URL to BoltGet via `boltget://add?u=<url>&r=<referrer>` |
| 3SVerse brand UI | Full xfer design system: the 3SVerse wordmark, hero spiral, glossy orb, cards and cyan→magenta CTAs — with proper **dark and light themes** (persisted, DWM-aware title bar) |
| Tray resident | Close the window and BoltGet keeps working from the tray; completion and error balloon notifications |
| 100% local | No account, no cloud, no telemetry. WinHTTP engine, single native exe, no runtime dependencies |

## Speed units (read this once)

BoltGet displays network speed in **bits per second** with the correct lowercase
**b**: `Kb/s` (kilobits/s), `Mb/s` (megabits/s), `Gb/s`. One value is shown at a
time, auto-scaled. This is the network-industry convention (the same unit your
internet package is sold in) and is deliberately different from **file sizes**,
which are shown in bytes (`KB`, `MB`, `GB`) — 8 bits = 1 byte.

## Install

### Setup (recommended)
1. Download `BoltGet_v1.2.0_Setup.exe` from the [releases page](https://github.com/abaduchanna/3SVerse_BoltGet/releases).
2. Run it — no admin rights needed (installs per-user).
3. Keep **Auto-install BoltGet Downloader extension** checked; the installer writes
   persistent per-user policies for Chrome, Edge, Brave, Opera, Vivaldi,
   Yandex, Chromium and Firefox. These are pre-provisioned even for supported
   browsers installed later, so the browser picks up the extension on launch.
4. **Restart your browsers once** — policy-installed extensions load at browser start.
5. Right-click any file link → *Download with BoltGet*.

### Portable
Unzip `BoltGet_Portable.zip` anywhere and run `BoltGet.exe`. Browser integration
and the `boltget://` protocol are not registered by the portable build.

## Browser extension details

- Supported Chromium browsers load the extension through `ExtensionInstallForcelist` +
  `ExtensionInstallSources` user policies pointing at the self-hosted CRX3 on
  GitHub Pages (`update.xml` at `https://abaduchanna.github.io/3SVerse_BoltGet/update.xml`).
- Firefox: the XPI is registered via the Firefox `Extensions\Install` policy — this
  works on **Firefox ESR / Dev / Nightly**; release-channel Firefox only accepts
  *signed* add-ons, so there it can be loaded temporarily via `about:debugging`.
- A full installer log (browsers detected, every policy write, verification
  read-back) is written to `%LOCALAPPDATA%\3SVerse\BoltGet\install.log`.
- Uninstalling BoltGet removes every policy it wrote (only if it still owns them).

Manual option: download `BoltGet_Extension_Chrome.zip`, enable Developer mode on
`chrome://extensions`, and *Load unpacked*.

## Using BoltGet

- **Add URL** — paste any HTTP(S) link; set the save-as name and folder.
- **Start / Start all / Stop / Stop all** — queue control.
- **Delete** — removes from list; you choose whether the file is deleted too.
- Right-click a row for: open file / open folder / resume / pause / restart /
  copy URL / delete. Double-click opens the finished file.
- **Options** — segments per download (1–32), max active downloads (1–10),
  download folder, clipboard monitor toggle, browser bridge (on/off, port,
  token with one-click regeneration — the extension's Options page needs the
  same port and token; a *Test connection* button verifies the pair).

Everything is stored under `HKCU\Software\3SVerse\BoltGet` and the download
folder — leave nothing behind when you uninstall.

## Build from source

```
windres src/res.rc -O coff -o src/res_res.o
gcc src/main.c src/engine.c src/util.c src/bridge.c src/hls.c src/tool.c src/browser.c ^
    src/res_res.o -o BoltGet.exe -mwindows -O1 -lwinhttp -lws2_32 -ladvapi32 -lcomctl32 ^
    -lshell32 -lole32 -lgdi32 -luser32 -lbcrypt -lshlwapi -luxtheme -s
```

CI (`.github/workflows/windows.yml`) builds the exe, packs the browser extensions,
builds the installer with Inno Setup, publishes the CRX3/XPI/update.xml to the
`gh-pages` branch and attaches everything to the release on `boltget-v*` tags.

## Project layout

```
src/            BoltGet.exe sources: main.c UI, engine.c downloader, hls.c streams,
                tool.c video helper, browser.c extension installer, bridge.c extension bridge, util.c
src/res/        icon, manifest, brand art (logo / spiral / orb RCDATA)
extension/      BoltGet Downloader browser extension (MV3 + Firefox)
scripts/        CRX3 packer/verifier + asset generator
signing/        extension signing key (pins the extension ID)
installer.iss   Inno Setup script (per-user, browser policies, protocol)
```

## Privacy

BoltGet talks only to the server of the file you are downloading. No analytics,
no crash reporting, no phone-home. The extension talks to the loopback bridge on
`127.0.0.1` (port and token are shown in BoltGet Options), reads site cookies
for captures you trigger, and stores its settings in sync storage — nothing else.

## License

MIT — Copyright (c) 2026 Abad Umair Channa / 3S Verse (www.3sverse.com)
