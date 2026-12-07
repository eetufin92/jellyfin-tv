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

if [[ "$TARGET_ARCH" == "x86_64" ]]; then
  ORT_DIR="$ROOT_DIR/deps-win-ort"
  if [[ ! -f "$ORT_DIR/include/onnxruntime_c_api.h" || ! -f "$ORT_DIR/bin/onnxruntime.dll" || ! -f "$ORT_DIR/bin/DirectML.dll" ]]; then
    echo "==> Fetching ONNX Runtime DirectML (1.24.4) + DirectML (1.15.4) for win-x64..."
    mkdir -p "$ORT_DIR/include" "$ORT_DIR/bin"
    python3 - "$ORT_DIR" <<'PY'
import io, sys, urllib.request, zipfile
from pathlib import Path

ort_dir = Path(sys.argv[1])
inc_dir = ort_dir / "include"
bin_dir = ort_dir / "bin"

ort_url = "https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime.directml/1.24.4/microsoft.ml.onnxruntime.directml.1.24.4.nupkg"
dml_url = "https://api.nuget.org/v3-flatcontainer/microsoft.ai.directml/1.15.4/microsoft.ai.directml.1.15.4.nupkg"

with zipfile.ZipFile(io.BytesIO(urllib.request.urlopen(ort_url).read())) as zf:
    for info in zf.infolist():
        if info.filename.startswith("build/native/include/") and info.filename.endswith(".h"):
            out = inc_dir / Path(info.filename).name
            out.write_bytes(zf.read(info))
        elif info.filename in (
            "runtimes/win-x64/native/onnxruntime.dll",
            "runtimes/win-x64/native/onnxruntime_providers_shared.dll",
        ):
            out = bin_dir / Path(info.filename).name
            out.write_bytes(zf.read(info))

with zipfile.ZipFile(io.BytesIO(urllib.request.urlopen(dml_url).read())) as zf:
    out = bin_dir / "DirectML.dll"
    out.write_bytes(zf.read("bin/x64-win/DirectML.dll"))
PY
  fi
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
mkdir -p "$DIST_DIR/shaders" "$DIST_DIR/portable" "$DIST_DIR/models"
install -m 755 build-win/jellyfin-tv.exe "$DIST_DIR/jellyfin-tv.exe"
install -m 644 shaders/*.glsl "$DIST_DIR/shaders/"
install -m 644 LICENSE README.md "$DIST_DIR/"
if [[ "$TARGET_ARCH" == "x86_64" && -d "$ROOT_DIR/deps-win-ort/bin" ]]; then
  cp -f "$ROOT_DIR/deps-win-ort/bin/"*.dll "$DIST_DIR/"
  python3 - "$DIST_DIR" <<'PY'
import glob, shutil, struct, sys
from pathlib import Path

dist_dir = Path(sys.argv[1])
crt_names = ["vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll", "concrt140.dll"]
search_dirs = [
    *sorted(glob.glob(r"C:\Program Files\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT"), reverse=True),
    *sorted(glob.glob(r"C:\Program Files (x86)\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT"), reverse=True),
    r"C:\Windows\System32",
]

def is_pe64(p: Path) -> bool:
    try:
        data = p.read_bytes()[:512]
        if data[:2] != b"MZ": return False
        off = struct.unpack_from("<I", data, 0x3C)[0]
        return struct.unpack_from("<H", data, off + 24)[0] == 0x20B
    except Exception:
        return False

for name in crt_names:
    for d in search_dirs:
        cand = Path(d) / name
        if cand.is_file() and is_pe64(cand):
            shutil.copy2(cand, dist_dir / name)
            print(f"==> Bundled MSVC CRT: {cand}")
            break
PY
fi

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
import os, shutil, struct, sys
from pathlib import Path

dist_dir = Path(sys.argv[1])
bin_dir = Path(sys.argv[2].rstrip("/\\")) / "bin"

if not bin_dir.is_dir():
    raise RuntimeError(f"MSYS2 bin_dir does not exist: {bin_dir}")

def pe_imported_dlls(path: Path) -> list[str]:
    data = path.read_bytes()
    if len(data) < 0x40 or data[:2] != b"MZ":
        return []
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if e_lfanew + 24 > len(data) or data[e_lfanew:e_lfanew + 4] != b"PE\x00\x00":
        return []
    coff_off = e_lfanew + 4
    num_sections = struct.unpack_from("<H", data, coff_off + 2)[0]
    opt_size = struct.unpack_from("<H", data, coff_off + 16)[0]
    opt_off = coff_off + 20
    if opt_off + 2 > len(data):
        return []
    magic = struct.unpack_from("<H", data, opt_off)[0]
    if magic == 0x20B:  # PE32+ (x86_64 / ARM64)
        image_base = struct.unpack_from("<Q", data, opt_off + 24)[0]
        num_rva = struct.unpack_from("<I", data, opt_off + 108)[0]
        dd_off = opt_off + 112
    elif magic == 0x10B:  # PE32
        image_base = struct.unpack_from("<I", data, opt_off + 28)[0]
        num_rva = struct.unpack_from("<I", data, opt_off + 92)[0]
        dd_off = opt_off + 96
    else:
        return []

    sec_off = opt_off + opt_size
    sections = []
    for i in range(num_sections):
        off = sec_off + i * 40
        if off + 40 > len(data):
            break
        vsize, vaddr, raw_size, raw_ptr = struct.unpack_from("<IIII", data, off + 8)
        sections.append((vaddr, max(vsize, raw_size), raw_ptr, raw_size))

    def rva_to_off(rva: int) -> int | None:
        for vaddr, span, raw_ptr, raw_size in sections:
            if vaddr <= rva < vaddr + span:
                foff = raw_ptr + (rva - vaddr)
                if 0 <= foff < raw_ptr + raw_size and foff < len(data):
                    return foff
        return None

    def read_cstr(rva: int) -> str:
        foff = rva_to_off(rva)
        if foff is None:
            return ""
        end = data.find(b"\x00", foff)
        if end == -1:
            return ""
        return data[foff:end].decode("ascii", errors="ignore")

    deps: list[str] = []
    if num_rva > 1 and dd_off + 16 <= len(data):
        imp_rva, _ = struct.unpack_from("<II", data, dd_off + 8)
        if imp_rva:
            pos = rva_to_off(imp_rva)
            while pos is not None and pos + 20 <= len(data):
                oft, ts, fwd, name_rva, ft = struct.unpack_from("<5I", data, pos)
                if (oft | ts | fwd | name_rva | ft) == 0 or name_rva == 0:
                    break
                name = read_cstr(name_rva)
                if name:
                    deps.append(name)
                pos += 20

    if num_rva > 13 and dd_off + 14 * 8 <= len(data):
        del_rva, _ = struct.unpack_from("<II", data, dd_off + 13 * 8)
        if del_rva:
            pos = rva_to_off(del_rva)
            while pos is not None and pos + 32 <= len(data):
                attrs, name_val = struct.unpack_from("<II", data, pos)
                if (attrs | name_val) == 0 or name_val == 0:
                    break
                name_rva = name_val if (attrs & 1) else (name_val - image_base)
                if 0 < name_rva < 0x100000000:
                    name = read_cstr(int(name_rva))
                    if name:
                        deps.append(name)
                pos += 32

    return deps

bin_index = {p.name.lower(): p for p in bin_dir.iterdir() if p.is_file() and p.suffix.lower() == ".dll"}
seen_bins: set[str] = set()
copied = {p.name.lower() for p in dist_dir.glob("*.dll")}

while True:
    targets = [p for ext in ("*.exe", "*.dll") for p in dist_dir.rglob(ext) if str(p) not in seen_bins]
    if not targets:
        break
    added_any = False
    for t in targets:
        seen_bins.add(str(t))
        for dll_name in pe_imported_dlls(t):
            low = dll_name.lower()
            if low in copied:
                continue
            src = bin_index.get(low)
            if src is not None:
                shutil.copy2(src, dist_dir / src.name)
                copied.add(low)
                added_any = True
    if not added_any and all(str(p) in seen_bins for ext in ("*.exe", "*.dll") for p in dist_dir.rglob(ext)):
        break

print(f"Scanned {len(seen_bins)} PE binaries; bundled {len(copied)} top-level DLLs from {bin_dir}")
PY
}

copy_dll_closure
echo "==> Verifying bundled PE closure..."
if command -v objdump >/dev/null 2>&1 || command -v llvm-objdump >/dev/null 2>&1; then
  OBJD="$(command -v llvm-objdump || command -v objdump)"
  "$OBJD" -p "$DIST_DIR/jellyfin-tv.exe" | grep "DLL Name:" || true
fi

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
