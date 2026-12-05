#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

: "${QT_ROOT_DIR:?Set QT_ROOT_DIR to the Qt 6 android_arm64_v8a root}"
: "${ANDROID_HOME:?Set ANDROID_HOME / ANDROID_SDK_ROOT}"
export ANDROID_SDK_ROOT="${ANDROID_SDK_ROOT:-$ANDROID_HOME}"
: "${ANDROID_NDK_ROOT:?Set ANDROID_NDK_ROOT}"

QT_CMAKE="${QT_ROOT_DIR}/bin/qt-cmake"
if [[ ! -x "$QT_CMAKE" ]]; then
  echo "ERROR: qt-cmake not found at $QT_CMAKE" >&2
  exit 1
fi

HOST_ARGS=()
if [[ -n "${QT_HOST_PATH:-}" ]]; then
  HOST_ARGS+=(-DQT_HOST_PATH="$QT_HOST_PATH")
fi

WORK_DIR="$ROOT_DIR/deps-android"
LIBMPV_DIR="$WORK_DIR/libmpv"
DEPS_PREFIX="$WORK_DIR/prefix"
mkdir -p "$LIBMPV_DIR/include/mpv" "$LIBMPV_DIR/lib/arm64-v8a" "$DEPS_PREFIX"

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
  git clone --depth 1 --branch v0.40.0 https://github.com/mpv-player/mpv.git "$WORK_DIR/mpv-src" \
    || git clone --depth 1 https://github.com/mpv-player/mpv.git "$WORK_DIR/mpv-src"
  cp -f "$WORK_DIR/mpv-src/include/mpv/"*.h "$LIBMPV_DIR/include/mpv/" 2>/dev/null \
    || cp -f "$WORK_DIR/mpv-src/libmpv/"*.h "$LIBMPV_DIR/include/mpv/"
  rm -rf "$WORK_DIR/mpv-src"
fi

# 2. Install KDE extra-cmake-modules + build MpvQt for Android arm64-v8a
if [[ ! -f "$DEPS_PREFIX/lib/cmake/MpvQt/MpvQtConfig.cmake" ]]; then
  echo "==> Installing KDE extra-cmake-modules..."
  git clone --depth 1 https://invent.kde.org/frameworks/extra-cmake-modules.git "$WORK_DIR/ecm-src"
  cmake -S "$WORK_DIR/ecm-src" -B "$WORK_DIR/ecm-build" -DCMAKE_INSTALL_PREFIX="$DEPS_PREFIX" -DBUILD_TESTING=OFF -DBUILD_HTML_DOCS=OFF -DBUILD_MAN_DOCS=OFF -DBUILD_QTHELP_DOCS=OFF
  cmake --install "$WORK_DIR/ecm-build"
  rm -rf "$WORK_DIR/ecm-src" "$WORK_DIR/ecm-build"

  echo "==> Building MpvQt for Android arm64-v8a..."
  git clone --depth 1 --branch v1.2.0 https://invent.kde.org/libraries/mpvqt.git "$WORK_DIR/mpvqt-src" \
    || git clone --depth 1 https://invent.kde.org/libraries/mpvqt.git "$WORK_DIR/mpvqt-src"
  "$QT_CMAKE" -S "$WORK_DIR/mpvqt-src" -B "$WORK_DIR/mpvqt-build" -G Ninja \
    "${HOST_ARGS[@]}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$DEPS_PREFIX" \
    -DCMAKE_PREFIX_PATH="${QT_ROOT_DIR};${DEPS_PREFIX}" \
    -DCMAKE_FIND_ROOT_PATH="${QT_ROOT_DIR};${DEPS_PREFIX}" \
    -DECM_DIR="$DEPS_PREFIX/share/ECM/cmake" \
    -DBUILD_SHARED_LIBS=ON \
    -DLibmpv_INCLUDE_DIR="$LIBMPV_DIR/include" \
    -DLibmpv_INCLUDE_DIRS="$LIBMPV_DIR/include" \
    -DLibmpv_LIBRARY="$LIBMPV_DIR/lib/arm64-v8a/libmpv.so" \
    -DLibmpv_LIBRARIES="$LIBMPV_DIR/lib/arm64-v8a/libmpv.so"
  cmake --build "$WORK_DIR/mpvqt-build" --parallel
  cmake --install "$WORK_DIR/mpvqt-build"
  rm -rf "$WORK_DIR/mpvqt-src" "$WORK_DIR/mpvqt-build"
fi

# 3. Stage Anime4K shaders into Android assets directory
mkdir -p "$ROOT_DIR/android/assets/shaders"
cp -f "$ROOT_DIR/shaders/"*.glsl "$ROOT_DIR/android/assets/shaders/"

# 4. Configure and build APK
rm -rf "$ROOT_DIR/build-android"
"$QT_CMAKE" -S "$ROOT_DIR" -B "$ROOT_DIR/build-android" -G Ninja \
  "${HOST_ARGS[@]}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="${QT_ROOT_DIR};${DEPS_PREFIX}" \
  -DCMAKE_FIND_ROOT_PATH="${QT_ROOT_DIR};${DEPS_PREFIX}" \
  -DMpvQt_DIR="$DEPS_PREFIX/lib/cmake/MpvQt" \
  -DLIBMPV_ROOT="$LIBMPV_DIR" \
  -DANDROID_ABI=arm64-v8a \
  -DQT_ANDROID_ABIS=arm64-v8a

cmake --build "$ROOT_DIR/build-android" --target apk --parallel

APK_PATH="$(find "$ROOT_DIR/build-android" -type f -name "*.apk" | head -n 1)"
if [[ -z "$APK_PATH" || ! -f "$APK_PATH" ]]; then
  echo "ERROR: Built APK not found under build-android/" >&2
  exit 1
fi

cp -f "$APK_PATH" "$ROOT_DIR/jellyfin-tv-android-arm64.apk"
sha256sum "$ROOT_DIR/jellyfin-tv-android-arm64.apk" > "$ROOT_DIR/jellyfin-tv-android-arm64.apk.sha256"
echo "==> Built: $ROOT_DIR/jellyfin-tv-android-arm64.apk"
