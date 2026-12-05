#!/usr/bin/env bash
set -euo pipefail

# Update or install jellyfin-tv on Steam Deck (Arch/CachyOS Sway kiosk or SteamOS Desktop/Gaming mode).
# Can be run directly from the repo or piped via:
#   curl -fsSL https://raw.githubusercontent.com/eetufin92/jellyfin-tv/main/scripts/update-steamdeck.sh | bash

REPO="eetufin92/jellyfin-tv"
ASSET_NAME="jellyfin-tv-linux-x86_64.tar.gz"
STATE_DIR="${XDG_STATE_HOME:-$HOME/.local/state}/jellyfin-tv"
STATE_FILE="$STATE_DIR/installed-tag"
SRC_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/jellyfin-tv-src"

MODE="release" # "release" | "source"
INSTALL_SCOPE="auto" # "auto" | "system" | "user"
TARGET_TAG=""
FORCE=0
CREATE_DESKTOP=1

usage() {
  cat <<'EOF'
Usage: update-steamdeck.sh [options]

Options:
  --from-source    Build & install from Git main branch (Meson/Ninja) instead of prebuilt Release
  --tag <tag>      Install a specific GitHub Release tag (e.g. v27) instead of latest
  --system         Install to /usr/local/bin and /usr/local/share/jellyfin-tv (uses sudo if needed)
  --user           Install to ~/.local/bin and ~/.local/share/jellyfin-tv (no sudo required)
  --no-desktop     Skip creating/updating ~/.local/share/applications/jellyfin-tv.desktop
  --force          Reinstall even if the latest tag is already recorded as installed
  -h, --help       Show this help message
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --from-source) MODE="source"; shift ;;
    --tag) TARGET_TAG="${2:?Missing tag value}"; shift 2 ;;
    --system) INSTALL_SCOPE="system"; shift ;;
    --user) INSTALL_SCOPE="user"; shift ;;
    --no-desktop) CREATE_DESKTOP=0; shift ;;
    --force) FORCE=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown option: $1" >&2; usage; exit 1 ;;
  esac
done

detect_install_paths() {
  if [[ "$INSTALL_SCOPE" == "auto" ]]; then
    local service_file="$HOME/.config/systemd/user/kiosk-jellyfin.service"
    if [[ -f "$service_file" ]] && grep -q "/usr/local/bin/jellyfin-tv" "$service_file"; then
      INSTALL_SCOPE="system"
    elif [[ -x "/usr/local/bin/jellyfin-tv" ]]; then
      INSTALL_SCOPE="system"
    elif command -v steamos-readonly >/dev/null 2>&1 && steamos-readonly status 2>/dev/null | grep -qi "enabled"; then
      INSTALL_SCOPE="user"
    elif [[ -w "/usr/local/bin" ]]; then
      INSTALL_SCOPE="system"
    else
      INSTALL_SCOPE="user"
    fi
  fi

  if [[ "$INSTALL_SCOPE" == "system" ]]; then
    BIN_DIR="/usr/local/bin"
    SHADER_DIR="/usr/local/share/jellyfin-tv/shaders"
    USE_SUDO=""
    if [[ ! -w "$BIN_DIR" ]] && command -v sudo >/dev/null 2>&1; then
      USE_SUDO="sudo"
    fi
  else
    BIN_DIR="$HOME/.local/bin"
    SHADER_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/jellyfin-tv/shaders"
    USE_SUDO=""
  fi
}

install_desktop_entry() {
  [[ "$CREATE_DESKTOP" -eq 1 ]] || return 0
  local app_dir="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
  mkdir -p "$app_dir"
  cat > "$app_dir/jellyfin-tv.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Jellyfin TV
Comment=Native Qt6 / libmpv Jellyfin client
Exec=${BIN_DIR}/jellyfin-tv
Terminal=false
Categories=AudioVideo;Video;Player;TV;
EOF
}

restart_service_if_needed() {
  if command -v systemctl >/dev/null 2>&1 && systemctl --user is-active --quiet kiosk-jellyfin.service 2>/dev/null; then
    echo "==> Restarting kiosk-jellyfin.service..."
    systemctl --user restart kiosk-jellyfin.service
    systemctl --user --no-pager --lines=5 status kiosk-jellyfin.service || true
  elif pgrep -x jellyfin-tv >/dev/null 2>&1; then
    echo "==> Note: jellyfin-tv is currently running; restart the app to use the updated binary."
  fi
}

TMP_DIR="$(mktemp -d)"
cleanup() {
  rm -rf "$TMP_DIR"
}
trap cleanup EXIT

detect_install_paths
echo "==> Target install prefix: $BIN_DIR (shaders: $SHADER_DIR, scope=$INSTALL_SCOPE)"

if [[ "$MODE" == "source" ]]; then
  REPO_DIR=""
  if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    TOP="$(git rev-parse --show-toplevel)"
    if [[ -f "$TOP/meson.build" ]] && grep -q "jellyfin-tv" "$TOP/meson.build"; then
      REPO_DIR="$TOP"
    fi
  fi

  if [[ -n "$REPO_DIR" ]]; then
    echo "==> Updating existing git checkout at $REPO_DIR..."
    git -C "$REPO_DIR" pull --ff-only
  else
    if [[ -d "$SRC_DIR/.git" ]]; then
      echo "==> Updating cached source checkout at $SRC_DIR..."
      git -C "$SRC_DIR" fetch --depth 1 origin main
      git -C "$SRC_DIR" reset --hard origin/main
    else
      echo "==> Cloning $REPO into $SRC_DIR..."
      mkdir -p "$(dirname "$SRC_DIR")"
      git clone --depth 1 "https://github.com/${REPO}.git" "$SRC_DIR"
    fi
    REPO_DIR="$SRC_DIR"
  fi

  BUILD_DIR="$TMP_DIR/build"
  PREFIX_ROOT="$(dirname "$BIN_DIR")"
  echo "==> Building from source with Meson & Ninja..."
  meson setup "$BUILD_DIR" "$REPO_DIR" --buildtype=release --prefix="$PREFIX_ROOT"
  ninja -C "$BUILD_DIR"
  QT_QPA_PLATFORM=offscreen meson test -C "$BUILD_DIR" --print-errorlogs

  echo "==> Installing to $BIN_DIR..."
  $USE_SUDO mkdir -p "$BIN_DIR" "$SHADER_DIR"
  $USE_SUDO install -m 755 "$BUILD_DIR/jellyfin-tv" "$BIN_DIR/jellyfin-tv"
  $USE_SUDO install -m 644 "$REPO_DIR"/shaders/*.glsl "$SHADER_DIR/"

  COMMIT_SHA="$(git -C "$REPO_DIR" rev-parse --short HEAD)"
  mkdir -p "$STATE_DIR"
  printf 'source:%s\n' "$COMMIT_SHA" > "$STATE_FILE"
  install_desktop_entry
  restart_service_if_needed
  echo "==> Updated jellyfin-tv from source ($COMMIT_SHA)!"
  exit 0
fi

# Release binary mode
if [[ -z "$TARGET_TAG" ]]; then
  echo "==> Checking latest release for $REPO..."
  TARGET_TAG="$(curl -fsSL "https://api.github.com/repos/${REPO}/releases/latest" \
    | sed -n 's/^[[:space:]]*"tag_name":[[:space:]]*"\([^"]*\)".*/\1/p' | head -n 1)"
  if [[ -z "$TARGET_TAG" ]]; then
    echo "ERROR: Could not determine latest release tag from GitHub API." >&2
    exit 1
  fi
fi

if [[ "$FORCE" -ne 1 && -f "$STATE_FILE" && "$(cat "$STATE_FILE")" == "$TARGET_TAG" && -x "$BIN_DIR/jellyfin-tv" ]]; then
  echo "==> jellyfin-tv is already at release $TARGET_TAG (pass --force to reinstall)."
  exit 0
fi

BASE_URL="https://github.com/${REPO}/releases/download/${TARGET_TAG}"
echo "==> Downloading ${ASSET_NAME} (${TARGET_TAG})..."
curl -fsSL -o "$TMP_DIR/${ASSET_NAME}" "${BASE_URL}/${ASSET_NAME}"
curl -fsSL -o "$TMP_DIR/${ASSET_NAME}.sha256" "${BASE_URL}/${ASSET_NAME}.sha256"

echo "==> Verifying SHA-256 checksum..."
(cd "$TMP_DIR" && sha256sum -c "${ASSET_NAME}.sha256")

tar -xzf "$TMP_DIR/${ASSET_NAME}" -C "$TMP_DIR"
NEW_BIN="$TMP_DIR/jellyfin-tv/jellyfin-tv"
if [[ ! -x "$NEW_BIN" ]]; then
  echo "ERROR: Extracted binary not found at $NEW_BIN" >&2
  exit 1
fi

echo "==> Checking shared library compatibility..."
MISSING_LIBS="$(ldd "$NEW_BIN" 2>&1 | grep "not found" || true)"
if [[ -n "$MISSING_LIBS" ]]; then
  echo "ERROR: Missing runtime libraries for prebuilt binary:" >&2
  echo "$MISSING_LIBS" >&2
  echo "Install required packages (qt6-base, qt6-declarative, qt6-websockets, qt6-svg, qt6-imageformats, mpv, mpvqt) or run with --from-source." >&2
  exit 1
fi

echo "==> Installing $TARGET_TAG to $BIN_DIR..."
$USE_SUDO mkdir -p "$BIN_DIR" "$SHADER_DIR"
$USE_SUDO install -m 755 "$NEW_BIN" "$BIN_DIR/jellyfin-tv"
$USE_SUDO install -m 644 "$TMP_DIR"/jellyfin-tv/shaders/*.glsl "$SHADER_DIR/"

mkdir -p "$STATE_DIR"
printf '%s\n' "$TARGET_TAG" > "$STATE_FILE"
install_desktop_entry
restart_service_if_needed
echo "==> Updated jellyfin-tv to $TARGET_TAG!"
