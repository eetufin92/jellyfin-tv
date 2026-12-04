# Jellyfin TV (Qt6 / QML + MpvQt)

A lightweight, native Wayland/X11 10-foot Jellyfin TV client built with **C++20, Qt6 Quick (QML), and `MpvQt` (`libmpv`)**. Designed for remote / D-pad navigation on a TV-connected Linux setup (including Steam Deck / Arch / CachyOS Sway kiosks, as well as standard Wayland or X11 desktops).

## Features

- **Lightweight Native UI:** Qt6 Quick + embedded `libmpv` (`MpvAbstractItem`) with hardware decoding (`hwdec=auto-safe`) and PipeWire/Pulse audio — no Electron/browser overhead.
- **10-Foot Remote Navigation:** Full D-pad, `OK`, `Back`, long-press `OK` context menu (`Play` / `Resume`, `Mark Watched/Unwatched`, `Media Info`, `View Details`), on-screen keyboard, and configurable UI scaling (`125%`–`185%`).
- **Live Server Sync:** Jellyfin WebSocket listener (`/socket`) automatically refreshes Home shelves and library views when media changes.
- **Deterministic Track & Shader Presets:** Configure audio/subtitle language preferences (e.g. `JPN Audio + ENG Subs`) and bundled **Anime4K** GLSL shaders (`Off` / `Anime4K Fast` / `Anime4K HQ`) globally, per-library, or per-series.
- **Instant Subtitles & `.chapters.txt` Support:** Pre-downloads external subtitles before playback start; displays Jellyfin chapters & `MediaSegments` on the OSD seek bar with configurable **Auto-Skip Intro** (plus Undo) and deterministic **Up Next** auto-play.
- **Optional Sway Refresh-Rate Switching:** When running under Sway (`$SWAYSOCK`), automatically detects the active output and its supported modes to match `23.976`/`24`/`25`/`50`/`59.94`/`60Hz` (`1080p` or `4K`) with a configurable HDMI resync delay, restoring desktop refresh rate when playback stops or switching workspaces.

## Dependencies

- C++20 compiler (`g++` or `clang`)
- `meson` + `ninja` + `pkg-config`
- Qt 6 (`Core`, `Gui`, `Quick`, `QuickControls2`, `Network`, `WebSockets`, `Svg`, `Test`)
- `mpv` (`libmpv`)
- `MpvQt` (KDE's QML `libmpv` wrapper)

On Arch / CachyOS:
```bash
sudo pacman -S meson ninja pkgconf qt6-base qt6-declarative qt6-websockets qt6-svg qt6-imageformats mpv mpvqt
```

## Prebuilt Releases

Prebuilt archives are published on [GitHub Releases](https://github.com/eetufin92/jellyfin-tv/releases):

- **Linux (`jellyfin-tv-linux-x86_64.tar.gz`)** — compiled on Arch Linux `x86_64` (requires the runtime packages above such as `qt6-*`, `mpv`, and `mpvqt`):
  ```bash
  tar -xzf jellyfin-tv-linux-x86_64.tar.gz
  ./jellyfin-tv/jellyfin-tv
  ```
- **Windows (`jellyfin-tv-windows-x86_64.zip` / `jellyfin-tv-windows-arm64.zip`)** — fully portable self-contained bundles (no admin or installer needed), including native ARM64 builds for Snapdragon X / Windows on ARM. Extract anywhere and run `jellyfin-tv.exe`. Config, presets, and cache stay inside the sibling `portable/` folder (or `%LOCALAPPDATA%\jellyfin-tv` if `portable/` is removed). Includes optional **Lossless Scaling** integration in Settings when Lossless Scaling is detected.

## Build, Test & Install

### Linux / Arch / CachyOS
```bash
meson setup build --buildtype=release
ninja -C build
meson test -C build --print-errorlogs
sudo ninja -C build install
```

### Windows (Portable via MSYS2 UCRT64 or CLANGARM64)
```bash
./scripts/build-windows-portable.sh
```

## Controls (10-Foot / TV Remote)

| Input | Action |
| --- | --- |
| **D-Pad / Arrow Keys** | Navigate shelves, grids, settings, or seek ±10s during playback |
| **OK / Enter** (tap) | Open item / play episode / toggle player OSD |
| **OK / Enter** (long-press ~500ms) | Context menu (`Play` / `Resume`, `Media Info`, `Mark Watched/Unwatched`, `View Details`) |
| **Back / Escape** | Navigate back / close overlay / exit player |

## Configuration

User settings and presets are stored locally (and never committed) in:
- `~/.config/jellyfin-tv/config.json`
- `~/.config/jellyfin-tv/presets.json`
- `~/.cache/jellyfin-tv/images/`

Authentication supports both username/password and Jellyfin **Quick Connect** on first launch.

## License

This project is licensed under the [MIT License](LICENSE).

Bundled Anime4K GLSL shaders in `shaders/` are from [bloc97/Anime4K](https://github.com/bloc97/Anime4K) (MIT License).

