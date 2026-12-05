# Jellyfin TV (Qt6 / QML + MpvQt)

A lightweight, native Jellyfin client built with **C++20, Qt6 Quick (QML), and `MpvQt` (`libmpv`)** for **Linux** (Wayland/X11 & Sway TV kiosks), **Windows** (`x86_64` & `ARM64` portable), and **Android** (`arm64-v8a` tablets, phones, and Android TV).

## Features

- **Lightweight Native Player:** Qt6 Quick + embedded `libmpv` (`MpvAbstractItem`) with hardware decoding (`auto-safe` on desktop, `mediacodec-copy` on Android), PipeWire/Pulse (Linux), WASAPI (Windows), AudioTrack/OpenSL ES (Android), and bundled OpenSSL 3 for HTTPS/WSS.
- **HDR → SDR Tone Mapping:** Configurable in Settings (`Auto`, `BT.2446a (Fast / HQ Peak)`, `Spline (Fast / HQ Peak)`, `Clip`; defaults to `BT.2446a (HQ Peak)` on Android and `Auto` on desktop).
- **10-Foot Remote, Mouse & Touch Support:**
  - Full D-pad / keyboard navigation, `OK` long-press / right-click / touch hold context menu (`Play` / `Resume`, `Mark Watched/Unwatched`, `Media Info`, `View Details`), on-screen & native mobile text input, scrollable seasons, and **Unwatched Only** filtering.
  - Mouse hover focus highlights, 2.5s cursor auto-hide during desktop video playback, resizable **Windowed / Fullscreen** mode (`F11` / `Alt+Enter`), and top-bar `✕ Close` button on desktop.
  - Configurable UI scaling (`85%`–`185%`).
- **Mobile / Tablet Video Gestures** *(shown only on Android touchscreen phones & tablets — hidden on Desktop & Android TV)*:
  - Vertical swipe left/right: window brightness / media volume with progress HUD
  - Horizontal swipe: seek scrub preview
  - Double-tap left/right: skip `±Seek Step` (rapid taps stack); double-tap center: Play/Pause
  - Press & hold: `2x` playback speed while held
  - 2-finger pinch: toggle Fill Screen / Fit Screen (`panscan`)
  - Centered `⏪ / ▶⏸ / ⏩` Play/Pause transport overlay when OSD is open, draggable OSD seekbar, and `🔒 Lock` touch-lock button
- **Live Server Sync:** Jellyfin WebSocket listener (`/socket`) automatically refreshes Home shelves and library views when media changes.
- **Deterministic Track & Shader Presets:** Configure audio/subtitle language preferences (e.g. `JPN Audio + ENG Subs`) and bundled **Anime4K** GLSL shaders (`Off` / `Anime4K Fast` / `Anime4K HQ`) globally, per-library, or per-series.
- **Instant Subtitles & `.chapters.txt` Support:** Pre-downloads external subtitles before playback start; displays Jellyfin chapters & `MediaSegments` on the OSD seek bar with configurable **Auto-Skip Intro** (plus Undo) and **Up Next** auto-play.
- **Dynamic Resolution & Refresh-Rate Switching (Linux Sway & Windows):** Automatically matches display resolution and/or refresh rate (`23.976`/`24`/`25`/`50`/`59.94`/`60Hz`) during playback on Linux Sway (`$SWAYSOCK`) and Windows (`Cinema Match (Res + Hz)`, `Refresh Rate Only`, or `Off`), restoring desktop mode on stop.
- **Optional Lossless Scaling Integration (Windows):** Detects Steam/standalone Lossless Scaling installs with Borderless Window and Auto hotkey modes in Settings.

## Dependencies

### Linux / Desktop (Meson)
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

Prebuilt packages are published on [GitHub Releases](https://github.com/eetufin92/jellyfin-tv/releases):

- **Linux (`jellyfin-tv-linux-x86_64.tar.gz`)** — compiled on Arch Linux `x86_64` (requires the runtime packages above such as `qt6-*`, `mpv`, and `mpvqt`):
  ```bash
  tar -xzf jellyfin-tv-linux-x86_64.tar.gz
  ./jellyfin-tv/jellyfin-tv
  ```
- **Windows (`jellyfin-tv-windows-x86_64.zip` / `jellyfin-tv-windows-arm64.zip`)** — fully portable self-contained bundles (no admin or installer needed), including native ARM64 builds for Snapdragon X / Windows on ARM. Extract anywhere and run `jellyfin-tv.exe`. Config, presets, and cache stay inside the sibling `portable/` folder (or `%LOCALAPPDATA%\jellyfin-tv` if `portable/` is removed).
- **Android (`jellyfin-tv-android-arm64.apk`)** — `arm64-v8a` APK (Android 8.0+ / API 26+) for tablets, phones, and Android TV. Sideload `jellyfin-tv-android-arm64.apk` directly.

## Build, Test & Install

### Linux / Arch / CachyOS
```bash
meson setup build --buildtype=release
ninja -C build
meson test -C build --print-errorlogs
sudo ninja -C build install
```

### Steam Deck Updater (Arch / CachyOS Kiosk or SteamOS)
```bash
./scripts/update-steamdeck.sh
# Or directly without cloning:
bash <(curl -fsSL https://raw.githubusercontent.com/eetufin92/jellyfin-tv/main/scripts/update-steamdeck.sh)
```
Downloads and verifies the latest Linux release (or builds from `main` with `--from-source`), installs into `/usr/local` (or `~/.local` on read-only SteamOS), checks shared libraries, and restarts `kiosk-jellyfin.service` if active.

### Windows (Portable via MSYS2 UCRT64 or CLANGARM64)
```bash
./scripts/build-windows-portable.sh
```

### Android (`arm64-v8a` APK via Qt 6.7.3 + NDK 26 + CMake)
```bash
QT_ROOT_DIR=/path/to/Qt/6.7.3/android_arm64_v8a \
QT_HOST_PATH=/path/to/Qt/6.7.3/gcc_64 \
ANDROID_HOME=/path/to/Android/Sdk \
ANDROID_NDK_ROOT=/path/to/Android/Sdk/ndk/26.3.11579264 \
./scripts/build-android-arm64.sh
```

For consistent release APK signing in GitHub Actions (so updates install over previous versions without uninstalling), add `KEYSTORE` (base64-encoded `.jks`), `KEY_ALIAS`, `KEYSTORE_PASSWORD`, and `KEY_PASSWORD` to the repository's `Release` environment secrets; otherwise CI falls back to an auto-generated debug keystore.

## Controls

### Desktop & TV Remote
| Input | Action |
| --- | --- |
| **D-Pad / Arrow Keys** | Navigate shelves, grids, settings, or seek ±10s during playback |
| **OK / Enter** (tap) | Open item / play episode / toggle player OSD |
| **OK / Enter** (long-press ~500ms) / **Right-click** | Context menu (`Play` / `Resume`, `Media Info`, `Mark Watched/Unwatched`, `View Details`) |
| **Back / Escape** | Navigate back / close overlay / exit player |
| **F11 / Alt+Enter** *(desktop)* | Toggle Windowed / Fullscreen mode |

### Mobile / Tablet Touch Playback
| Gesture | Action |
| --- | --- |
| **Single Tap** | Show / hide player OSD (with centered `⏪ / ▶⏸ / ⏩` overlay) |
| **Double-Tap Left / Right** | Seek `-Seek Step` / `+Seek Step` (chains on rapid taps) |
| **Double-Tap Center** | Play / Pause |
| **Horizontal Swipe** | Seek scrub preview |
| **Vertical Swipe (Left / Right)** | Screen brightness / media volume |
| **Press & Hold** | Temporary `2x` playback speed |
| **2-Finger Pinch** | Toggle Fill / Fit aspect crop |

## Configuration

User settings, presets, and cached images are stored locally (and never committed) in:
- **Linux:** `~/.config/jellyfin-tv/` and `~/.cache/jellyfin-tv/images/`
- **Windows:** sibling `portable/` folder next to `jellyfin-tv.exe` (or `%LOCALAPPDATA%\jellyfin-tv` if absent)
- **Android:** app-private `AppConfigLocation` / `AppDataLocation` / `CacheLocation`

Authentication supports both username/password and Jellyfin **Quick Connect** on first launch.

## License

This project is licensed under the [MIT License](LICENSE).

Bundled Anime4K GLSL shaders in `shaders/` are from [bloc97/Anime4K](https://github.com/bloc97/Anime4K) (MIT License).
