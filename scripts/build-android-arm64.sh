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
OPENSSL_DIR="$WORK_DIR/openssl"
MPVQT_SRC="$WORK_DIR/mpvqt-src"
MPVQT_GEN="$WORK_DIR/mpvqt-gen"
SDK_VIEW="$WORK_DIR/android-sdk"
mkdir -p "$LIBMPV_DIR/include/mpv" "$LIBMPV_DIR/lib/arm64-v8a" "$OPENSSL_DIR/arm64-v8a" "$MPVQT_GEN/MpvQt" "$SDK_VIEW/platforms"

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

# 2b. Fetch OpenSSL 3 (arm64-v8a) for Qt 6 Android HTTPS/WSS TLS support
for ssl_lib in libcrypto_3.so libssl_3.so; do
  if [[ ! -s "$OPENSSL_DIR/arm64-v8a/$ssl_lib" ]]; then
    echo "==> Downloading KDAB android_openssl ($ssl_lib for arm64-v8a)..."
    curl -fsSL -o "$OPENSSL_DIR/arm64-v8a/$ssl_lib" \
      "https://raw.githubusercontent.com/KDAB/android_openssl/master/ssl_3/arm64-v8a/$ssl_lib"
  fi
done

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
  -DANDROID_OPENSSL_DIR="$OPENSSL_DIR" \
  -DMPVQT_SRC_DIR="$MPVQT_SRC" \
  -DMPVQT_GEN_DIR="$MPVQT_GEN" \
  -DANDROID_ABI=arm64-v8a \
  -DQT_ANDROID_ABIS=arm64-v8a

echo "==> Deployment settings:"
cat "$ROOT_DIR/build-android/android-jellyfin-tv-deployment-settings.json" || true

cmake --build "$ROOT_DIR/build-android" --target apk --parallel

echo "==> APKs produced under build-android/:"
find "$ROOT_DIR/build-android" -type f -name "*.apk" -exec ls -lh {} +

APK_PATH="$(find "$ROOT_DIR/build-android/android-build/build/outputs/apk" -type f -name "*-unsigned.apk" 2>/dev/null | head -n 1 || true)"
if [[ -z "$APK_PATH" ]]; then
  APK_PATH="$(find "$ROOT_DIR/build-android/android-build/build/outputs/apk" -type f -name "*.apk" 2>/dev/null | head -n 1 || true)"
fi
if [[ -z "$APK_PATH" ]]; then
  APK_PATH="$(find "$ROOT_DIR/build-android" -type f -name "*.apk" | head -n 1)"
fi
if [[ -z "$APK_PATH" || ! -f "$APK_PATH" ]]; then
  echo "ERROR: Built APK not found under build-android/" >&2
  exit 1
fi
echo "==> Selected APK_PATH=$APK_PATH"

ZIPALIGN="$(find -L "$ANDROID_HOME/build-tools" -type f -name zipalign | sort -r | head -n 1)"
APKSIGNER="$(find -L "$ANDROID_HOME/build-tools" -type f -name apksigner | sort -r | head -n 1)"
AAPT2="$(find -L "$ANDROID_HOME/build-tools" -type f -name aapt2 | sort -r | head -n 1)"
if [[ -z "$ZIPALIGN" || -z "$APKSIGNER" || -z "$AAPT2" ]]; then
  echo "ERROR: Missing build-tools binaries (zipalign=$ZIPALIGN apksigner=$APKSIGNER aapt2=$AAPT2)" >&2
  exit 1
fi

OUT_APK="$ROOT_DIR/jellyfin-tv-android-arm64.apk"
STRIPPED_APK="$WORK_DIR/stripped.apk"
ALIGNED_APK="$WORK_DIR/aligned.apk"
RELEASE_KS="$WORK_DIR/release.jks"
DEBUG_KS="$WORK_DIR/dev-debug.keystore"

TO_ALIGN="$APK_PATH"
if [[ "$APK_PATH" != *-unsigned.apk ]]; then
  cp -f "$APK_PATH" "$STRIPPED_APK"
  zip -d "$STRIPPED_APK" "META-INF/*" >/dev/null 2>&1 || true
  TO_ALIGN="$STRIPPED_APK"
fi

"$ZIPALIGN" -f -p 4 "$TO_ALIGN" "$ALIGNED_APK"

SIGN_KS=""
SIGN_ALIAS=""
SIGN_KS_PASS=""
SIGN_KEY_PASS=""

if [[ -n "${KEYSTORE_BASE64:-}" && -n "${KEY_ALIAS:-}" && -n "${KEYSTORE_PASSWORD:-}" ]]; then
  echo "==> Decoding release keystore from KEYSTORE secret..."
  if printf '%s' "$KEYSTORE_BASE64" | tr -d '[:space:]' | base64 --decode > "$RELEASE_KS" 2>/dev/null && [[ -s "$RELEASE_KS" ]]; then
    SIGN_KS="$RELEASE_KS"
    SIGN_ALIAS="$KEY_ALIAS"
    SIGN_KS_PASS="$KEYSTORE_PASSWORD"
    SIGN_KEY_PASS="${KEY_PASSWORD:-$KEYSTORE_PASSWORD}"
  else
    echo "WARNING: Failed to decode KEYSTORE secret; falling back to dev keystore." >&2
    rm -f "$RELEASE_KS"
  fi
elif [[ -n "${ANDROID_KEYSTORE_PATH:-}" && -f "${ANDROID_KEYSTORE_PATH:-}" && -n "${KEY_ALIAS:-}" && -n "${KEYSTORE_PASSWORD:-}" ]]; then
  echo "==> Using local keystore at $ANDROID_KEYSTORE_PATH..."
  SIGN_KS="$ANDROID_KEYSTORE_PATH"
  SIGN_ALIAS="$KEY_ALIAS"
  SIGN_KS_PASS="$KEYSTORE_PASSWORD"
  SIGN_KEY_PASS="${KEY_PASSWORD:-$KEYSTORE_PASSWORD}"
elif [[ -f "$ROOT_DIR/android/release.jks" && -n "${KEY_ALIAS:-}" && -n "${KEYSTORE_PASSWORD:-}" ]]; then
  echo "==> Using android/release.jks..."
  SIGN_KS="$ROOT_DIR/android/release.jks"
  SIGN_ALIAS="$KEY_ALIAS"
  SIGN_KS_PASS="$KEYSTORE_PASSWORD"
  SIGN_KEY_PASS="${KEY_PASSWORD:-$KEYSTORE_PASSWORD}"
fi

if [[ -z "$SIGN_KS" ]]; then
  echo "==> Release keystore secrets not found; signing with dev/debug keystore..."
  if [[ ! -f "$DEBUG_KS" ]]; then
    keytool -genkeypair -v -keystore "$DEBUG_KS" -storepass android -alias androiddebugkey -keypass android \
      -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=Android,C=US"
  fi
  SIGN_KS="$DEBUG_KS"
  SIGN_ALIAS="androiddebugkey"
  SIGN_KS_PASS="android"
  SIGN_KEY_PASS="android"
fi

"$APKSIGNER" sign \
  --ks "$SIGN_KS" \
  --ks-key-alias "$SIGN_ALIAS" \
  --ks-pass "pass:${SIGN_KS_PASS}" \
  --key-pass "pass:${SIGN_KEY_PASS}" \
  --v1-signing-enabled true \
  --v2-signing-enabled true \
  --v3-signing-enabled true \
  --out "$OUT_APK" \
  "$ALIGNED_APK"

rm -f "$STRIPPED_APK" "$ALIGNED_APK" "$RELEASE_KS"

echo "==> Verifying alignment, signature, native libs, and manifest badging..."
"$ZIPALIGN" -c -p 4 "$OUT_APK"
"$APKSIGNER" verify --verbose --print-certs "$OUT_APK"
echo "==> Packaged TLS / MPV native libs:"
unzip -l "$OUT_APK" | grep -E "lib/(arm64-v8a)/.*(crypto|ssl|tls|mpv).*\.so$"
unzip -l "$OUT_APK" | grep -q "lib/arm64-v8a/libcrypto_3.so"
unzip -l "$OUT_APK" | grep -q "lib/arm64-v8a/libssl_3.so"
unzip -l "$OUT_APK" | grep -q "lib/arm64-v8a/libmpv.so"
"$AAPT2" dump badging "$OUT_APK" | head -n 40

sha256sum "$OUT_APK" > "${OUT_APK}.sha256"
echo "==> Built: $OUT_APK"
