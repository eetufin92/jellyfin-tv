#!/usr/bin/env bash
set -euo pipefail

# Build a self-contained portable Windows bundle in MSYS2 UCRT64 (x86_64) or CLANGARM64 (arm64).
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

PREFIX="${MINGW_PREFIX:-/ucrt64}"
PKG_PREFIX="mingw-w64-ucrt-x86_64"
TARGET_ARCH="x86_64"
COMPILER_PKGS=("${PKG_PREFIX}-gcc")
if [[ "${MSYSTEM:-UCRT64}" == "MINGW64" ]]; then
  PREFIX="${MINGW_PREFIX:-/mingw64}"
  PKG_PREFIX="mingw-w64-x86_64"
  COMPILER_PKGS=("${PKG_PREFIX}-gcc")
elif [[ "${MSYSTEM:-UCRT64}" == "CLANGARM64" ]]; then
  PREFIX="${MINGW_PREFIX:-/clangarm64}"
  PKG_PREFIX="mingw-w64-clang-aarch64"
  TARGET_ARCH="arm64"
  COMPILER_PKGS=("${PKG_PREFIX}-clang" "${PKG_PREFIX}-lld" "${PKG_PREFIX}-llvm-tools")
fi
PREFIX_WIN="$(cygpath -m "$PREFIX" 2>/dev/null || echo "$PREFIX")"
export CMAKE_PREFIX_PATH="${PREFIX_WIN}${CMAKE_PREFIX_PATH:+;$CMAKE_PREFIX_PATH}"

echo "==> Using MSYS2 prefix: $PREFIX ($PREFIX_WIN, $PKG_PREFIX, arch=$TARGET_ARCH)"

if [[ "${SKIP_PACMAN:-0}" != "1" ]]; then
  pacman -S --noconfirm --needed \
    "${COMPILER_PKGS[@]}" \
    "${PKG_PREFIX}-meson" \
    "${PKG_PREFIX}-ninja" \
    "${PKG_PREFIX}-cmake" \
    "${PKG_PREFIX}-pkgconf" \
    "${PKG_PREFIX}-extra-cmake-modules" \
    "${PKG_PREFIX}-qt6-base" \
    "${PKG_PREFIX}-qt6-declarative" \
    "${PKG_PREFIX}-qt6-websockets" \
    "${PKG_PREFIX}-qt6-svg" \
    "${PKG_PREFIX}-qt6-imageformats" \
    "${PKG_PREFIX}-qt6-shadertools" \
    "${PKG_PREFIX}-mpv" \
    git
fi

if [[ ! -f "${PREFIX}/include/MpvQt/MpvAbstractItem" ]]; then
  echo "==> Building & installing KDE MpvQt into ${PREFIX}..."
  MPVQT_SRC="$(mktemp -d)"
  trap 'rm -rf "$MPVQT_SRC"' EXIT
  git clone --depth 1 --branch v1.2.0 https://invent.kde.org/libraries/mpvqt.git "$MPVQT_SRC/src" \
    || git clone --depth 1 https://invent.kde.org/libraries/mpvqt.git "$MPVQT_SRC/src"
  cmake -S "$MPVQT_SRC/src" -B "$MPVQT_SRC/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX_WIN" \
    -DBUILD_SHARED_LIBS=ON
  cmake --build "$MPVQT_SRC/build"
  cmake --install "$MPVQT_SRC/build"
fi

echo "==> Configuring and building jellyfin-tv..."
rm -rf build-win build-win-native.ini dist
MESON_ARGS=(--prefix="$PREFIX_WIN" --buildtype=release)
if [[ "$TARGET_ARCH" == "arm64" ]] && ! command -v windres >/dev/null 2>&1 && command -v llvm-windres >/dev/null 2>&1; then
  cat > build-win-native.ini <<'EOF'
[binaries]
windres = 'llvm-windres'
EOF
  MESON_ARGS+=(--native-file build-win-native.ini)
fi
meson setup build-win "${MESON_ARGS[@]}"
ninja -C build-win
rm -f build-win-native.ini

echo "==> Running unit tests..."
QT_QPA_PLATFORM=offscreen meson test -C build-win --print-errorlogs

echo "==> Staging portable bundle..."
DIST_DIR="$ROOT_DIR/dist/jellyfin-tv"
mkdir -p "$DIST_DIR/shaders" "$DIST_DIR/portable"
install -m 755 build-win/jellyfin-tv.exe "$DIST_DIR/jellyfin-tv.exe"
install -m 644 shaders/*.glsl "$DIST_DIR/shaders/"
install -m 644 LICENSE README.md "$DIST_DIR/"

WINDEPLOYQT="$(command -v windeployqt-qt6 || command -v windeployqt6 || command -v windeployqt)"
"$WINDEPLOYQT" \
  --qmldir "$ROOT_DIR/qml" \
  --no-translations \
  "$DIST_DIR/jellyfin-tv.exe"

# MSYS2 Qt6 looks in share/qt6/{plugins,qml} unless qt.conf maps them to the portable layout
cat > "$DIST_DIR/qt.conf" <<'EOF'
[Paths]
Prefix = .
Binaries = .
Libraries = .
Plugins = .
QmlImports = qml
Qml2Imports = qml
EOF

# Fallback check in case windeployqt skipped MSYS2 platform, TLS, or QML plugins
for pdir in platforms tls imageformats; do
  if [[ ! -d "$DIST_DIR/$pdir" ]] && [[ -d "$PREFIX/share/qt6/plugins/$pdir" ]]; then
    cp -a "$PREFIX/share/qt6/plugins/$pdir" "$DIST_DIR/"
  fi
done
if [[ ! -d "$DIST_DIR/qml/QtQuick" ]] && [[ -d "$PREFIX/share/qt6/qml/QtQuick" ]]; then
  mkdir -p "$DIST_DIR/qml"
  for mod in QtQml QtQuick Qt; do
    if [[ -d "$PREFIX/share/qt6/qml/$mod" ]]; then
      cp -a "$PREFIX/share/qt6/qml/$mod" "$DIST_DIR/qml/"
    fi
  done
fi

# Copy MpvQt, libmpv, and all transitive MinGW/Clang DLLs so it runs anywhere with zero installation
cp -f "$PREFIX"/bin/*MpvQt*.dll "$DIST_DIR/" 2>/dev/null || true
cp -f "$PREFIX"/bin/libmpv-*.dll "$DIST_DIR/" 2>/dev/null || true

copy_dll_closure() {
  python3 - "$DIST_DIR" "$PREFIX_WIN" <<'PY'
import os, shutil, subprocess, sys
from pathlib import Path

dist_dir = Path(sys.argv[1])
bin_dir = Path(sys.argv[2].rstrip("/\\")) / "bin"

if not bin_dir.is_dir():
    raise RuntimeError(f"MSYS2 bin_dir does not exist: {bin_dir}")

seen_bins = set()
copied = {p.name.lower() for p in dist_dir.glob("*.dll")}

while True:
    targets = [p for ext in ("*.exe", "*.dll") for p in dist_dir.rglob(ext) if str(p) not in seen_bins]
    if not targets:
        break
    added_any = False
    for t in targets:
        seen_bins.add(str(t))
        out = subprocess.check_output(["ldd", str(t)], text=True, errors="ignore")
        for line in out.splitlines():
            if "=>" not in line:
                continue
            lhs, rhs = (part.strip() for part in line.split("=>", 1))
            dll_path = rhs.split(" (", 1)[0].strip()
            low = dll_path.replace("\\", "/").lower()
            if "/windows/system32/" in low or "/windows/syswow64/" in low or "/windows/winsxs/" in low:
                continue
            cand_name = os.path.basename(dll_path) if ("/" in dll_path or "\\" in dll_path) else lhs
            if not cand_name:
                continue
            src = bin_dir / cand_name
            if src.exists() and cand_name.lower() not in copied:
                shutil.copy2(src, dist_dir / cand_name)
                copied.add(cand_name.lower())
                added_any = True
    if not added_any and all(str(p) in seen_bins for ext in ("*.exe", "*.dll") for p in dist_dir.rglob(ext)):
        break

print(f"Copied/bundled {len(copied)} top-level DLLs from {bin_dir}")
PY
}

copy_dll_closure
echo "==> Verifying bundled DLLs against isolated PATH..."
(
  SYSTEM32_POSIX="/c/Windows/System32"
  if [[ -n "${SYSTEMROOT:-}" ]]; then
    SYSTEM32_POSIX="$(cygpath -u "$SYSTEMROOT")/System32"
  fi
  export PATH="$DIST_DIR:$SYSTEM32_POSIX"
  ldd "$DIST_DIR/jellyfin-tv.exe" | grep -i "not found" && { echo "ERROR: Unresolved DLLs remain!"; exit 1; } || true
)

OUT_ZIP="jellyfin-tv-windows-${TARGET_ARCH}.zip"
echo "==> Creating portable archive ${OUT_ZIP}..."
python3 - "$ROOT_DIR/dist" "$ROOT_DIR/${OUT_ZIP}" <<'PY'
import os, sys, zipfile
from pathlib import Path

dist_root = Path(sys.argv[1])
zip_path = Path(sys.argv[2])

with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
    for root, dirs, files in os.walk(dist_root):
        rel_root = Path(root).relative_to(dist_root)
        if not files and not dirs:
            arc = rel_root.as_posix().rstrip("/") + "/"
            zf.writestr(zipfile.ZipInfo(arc), b"")
        for fname in sorted(files):
            full = Path(root) / fname
            arc = (rel_root / fname).as_posix()
            zf.write(full, arc)
PY

sha256sum "$ROOT_DIR/${OUT_ZIP}" > "$ROOT_DIR/${OUT_ZIP}.sha256"
echo "==> Done: $ROOT_DIR/${OUT_ZIP}"
