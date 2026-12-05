#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

: "${QT_ROOT_DIR:?Set QT_ROOT_DIR to the Qt 6 android_arm64_v8a root}"
: "${ANDROID_HOME:?Set ANDROID_HOME / ANDROID_SDK_ROOT}"
export ANDROID_SDK_ROOT="${ANDROID_SDK_ROOT:-$ANDROID_HOME}"
: "${ANDROID_NDK_ROOT:?Set ANDROID_NDK_ROOT}"

echo "==> QT_ROOT_DIR=$QT_ROOT_DIR"
echo "==> QT_HOST_PATH=${QT_HOST_PATH:-<unset>}"
echo "==> ANDROID_HOME=$ANDROID_HOME ANDROID_NDK_ROOT=$ANDROID_NDK_ROOT"

QT_CMAKE="${QT_ROOT_DIR}/bin/qt-cmake"
if [[ ! -x "$QT_CMAKE" ]]; then
  echo "ERROR: qt-cmake not found at $QT_CMAKE" >&2
  ls -la "${QT_ROOT_DIR}/bin" || true
  exit 1
fi

HOST_ARGS=()
if [[ -n "${QT_HOST_PATH:-}" ]]; then
  HOST_ARGS+=(-DQT_HOST_PATH="$QT_HOST_PATH")
fi

WORK_DIR="$ROOT_DIR/deps-android"
LIBMPV_DIR="$WORK_DIR/libmpv"
MPVQT_SRC="$WORK_DIR/mpvqt-src"
MPVQT_GEN="$WORK_DIR/mpvqt-gen"
SDK_VIEW="$WORK_DIR/android-sdk"
mkdir -p "$LIBMPV_DIR/include/mpv" "$LIBMPV_DIR/lib/arm64-v8a" "$MPVQT_GEN/MpvQt" "$SDK_VIEW/platforms"

# Provide an isolated SDK view exposing android-34 only so Qt 6.7's AGP 7.4.1 doesn't pick android-36
for sub in build-tools cmdline-tools emulator extras licenses ndk platform-tools tools; do
  if [[ -e "$ANDROID_HOME/$sub" ]]; then
    ln -sfn "$ANDROID_HOME/$sub" "$SDK_VIEW/$sub"
  fi
done
rm -rf "$SDK_VIEW/platforms"
mkdir -p "$SDK_VIEW/platforms"
if [[ -d "$ANDROID_HOME/platforms/android-34" ]]; then
  ln -sfn "$ANDROID_HOME/platforms/android-34" "$SDK_VIEW/platforms/android-34"
else
  ln -sfn "$(ls -d "$ANDROID_HOME"/platforms/android-3[0-4]* | sort -r | head -n 1)" "$SDK_VIEW/platforms/"
fi
export ANDROID_HOME="$SDK_VIEW"
export ANDROID_SDK_ROOT="$SDK_VIEW"
NDK_BASENAME="$(basename "$ANDROID_NDK_ROOT")"
if [[ -e "$SDK_VIEW/ndk/$NDK_BASENAME" ]]; then
  export ANDROID_NDK_ROOT="$SDK_VIEW/ndk/$NDK_BASENAME"
  export ANDROID_NDK_HOME="$ANDROID_NDK_ROOT"
  export ANDROID_NDK="$ANDROID_NDK_ROOT"
fi
echo "==> Isolated ANDROID_SDK_ROOT=$ANDROID_SDK_ROOT platforms=$(ls "$SDK_VIEW/platforms")"

# 1. Fetch prebuilt arm64-v8a libmpv.so + official libmpv headers
if [[ ! -f "$LIBMPV_DIR/lib/arm64-v8a/libmpv.so" ]]; then
  echo "==> Downloading prebuilt libmpv (arm64-v8a)..."
  curl -fsSL -o "$WORK_DIR/full-arm64-v8a.jar" \
    "https://github.com/media-kit/libmpv-android-video-build/releases/download/v1.1.11/full-arm64-v8a.jar"
  unzip -p "$WORK_DIR/full-arm64-v8a.jar" "lib/arm64-v8a/libmpv.so" > "$LIBMPV_DIR/lib/arm64-v8a/libmpv.so"
  rm -f "$WORK_DIR/full-arm64-v8a.jar"
fi

if [[ ! -f "$LIBMPV_DIR/include/mpv/client.h" ]]; then
  echo "==> Fetching libmpv headers..."
  rm -rf "$WORK_DIR/mpv-src"
  git clone --depth 1 --branch v0.40.0 https://github.com/mpv-player/mpv.git "$WORK_DIR/mpv-src" \
    || git clone --depth 1 https://github.com/mpv-player/mpv.git "$WORK_DIR/mpv-src"
  cp -f "$WORK_DIR/mpv-src/include/mpv/"*.h "$LIBMPV_DIR/include/mpv/" 2>/dev/null \
    || cp -f "$WORK_DIR/mpv-src/libmpv/"*.h "$LIBMPV_DIR/include/mpv/"
  rm -rf "$WORK_DIR/mpv-src"
fi

# 2. Fetch upstream KDE MpvQt source + generate standalone headers (compiled statically into APK)
if [[ ! -f "$MPVQT_SRC/src/mpvabstractitem.cpp" ]]; then
  echo "==> Fetching KDE MpvQt v1.1.1 source..."
  rm -rf "$MPVQT_SRC"
  git clone --depth 1 --branch v1.1.1 https://invent.kde.org/libraries/mpvqt.git "$MPVQT_SRC" \
    || git clone --depth 1 https://invent.kde.org/libraries/mpvqt.git "$MPVQT_SRC"
fi

cat > "$MPVQT_GEN/mpvqt_export.h" <<'EOF'
#pragma once
#define MPVQT_EXPORT
EOF
cat > "$MPVQT_GEN/mpvqt_version.h" <<'EOF'
#pragma once
#define MPVQT_VERSION_STRING "1.1.1"
#define MPVQT_VERSION 0x010101
EOF
cat > "$MPVQT_GEN/MpvQt/MpvAbstractItem" <<'EOF'
#include "mpvabstractitem.h"
EOF
cat > "$MPVQT_GEN/MpvQt/MpvController" <<'EOF'
#include "mpvcontroller.h"
EOF

# 3. Stage Anime4K shaders into Android assets directory
mkdir -p "$ROOT_DIR/android/assets/shaders"
cp -f "$ROOT_DIR/shaders/"*.glsl "$ROOT_DIR/android/assets/shaders/"

# 4. Configure and build APK
rm -rf "$ROOT_DIR/build-android"
"$QT_CMAKE" -S "$ROOT_DIR" -B "$ROOT_DIR/build-android" -G Ninja \
  "${HOST_ARGS[@]}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" \
  -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
  -DANDROID_PLATFORM=android-34 \
  -DLIBMPV_ROOT="$LIBMPV_DIR" \
  -DMPVQT_SRC_DIR="$MPVQT_SRC" \
  -DMPVQT_GEN_DIR="$MPVQT_GEN" \
  -DANDROID_ABI=arm64-v8a \
  -DQT_ANDROID_ABIS=arm64-v8a

echo "==> Deployment settings:"
cat "$ROOT_DIR/build-android/android-jellyfin-tv-deployment-settings.json" || true

cmake --build "$ROOT_DIR/build-android" --target apk --parallel

APK_PATH="$(find "$ROOT_DIR/build-android" -type f -name "*.apk" | head -n 1)"
if [[ -z "$APK_PATH" || ! -f "$APK_PATH" ]]; then
  echo "ERROR: Built APK not found under build-android/" >&2
  exit 1
fi

OUT_APK="$ROOT_DIR/jellyfin-tv-android-arm64.apk"
if [[ "$APK_PATH" == *-unsigned.apk ]]; then
  echo "==> Signing release APK with debug/dev keystore for sideloading..."
  ZIPALIGN="$(find "$ANDROID_HOME/build-tools" -name zipalign | sort -r | head -n 1)"
  APKSIGNER="$(find "$ANDROID_HOME/build-tools" -name apksigner | sort -r | head -n 1)"
  ALIGNED_APK="$WORK_DIR/aligned.apk"
  KEYSTORE="$WORK_DIR/dev-debug.keystore"
  if [[ ! -f "$KEYSTORE" ]]; then
    keytool -genkeypair -v -keystore "$KEYSTORE" -storepass android -alias androiddebugkey -keypass android \
      -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=Android,C=US"
  fi
  "$ZIPALIGN" -f -p 4 "$APK_PATH" "$ALIGNED_APK"
  "$APKSIGNER" sign --ks "$KEYSTORE" --ks-key-alias androiddebugkey --ks-pass pass:android --key-pass pass:android \
    --out "$OUT_APK" "$ALIGNED_APK"
  rm -f "$ALIGNED_APK"
else
  cp -f "$APK_PATH" "$OUT_APK"
fi

sha256sum "$OUT_APK" > "${OUT_APK}.sha256"
echo "==> Built: $OUT_APK"
