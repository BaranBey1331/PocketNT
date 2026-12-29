#!/usr/bin/env bash
# Builds PocketNT's standalone static ARM64 Linux release archive (pocketnt-linux-arm64.tar.gz)
# sharing the exact same NT kernel source tree (kernel/) used on Android.
# Clean room: no Windows files are included.
set -euo pipefail
cd "$(dirname "$0")/.."

if [ "$(uname -m)" != "aarch64" ] && [ "$(uname -m)" != "arm64" ]; then
    echo "[linux] error: pocketnt currently targets ARM64 Linux (found $(uname -m))." >&2
    exit 1
fi

BUILD_DIR="${BUILD_DIR:-build/linux}"
OUT_DIR="${OUT_DIR:-build/release}"
PKG_NAME="pocketnt-linux-arm64"
STAGE="$OUT_DIR/$PKG_NAME"

cmake -S kernel -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="${CXX:-clang++}" \
    -DCMAKE_ASM_COMPILER="${CC:-clang}" \
    -DCMAKE_CXX_FLAGS_RELEASE="-O3 -DNDEBUG -fomit-frame-pointer -pipe" \
    -DCMAKE_EXE_LINKER_FLAGS_RELEASE="-fuse-ld=lld"
cmake --build "$BUILD_DIR" --target pocketnt pntsetup --parallel "$(nproc)"

rm -rf "$STAGE" "$OUT_DIR/$PKG_NAME.tar.gz"
mkdir -p "$STAGE/scripts/local" "$STAGE/docker"

cp "$BUILD_DIR/pocketnt" "$STAGE/pocketnt"
cp "$BUILD_DIR/pntsetup" "$STAGE/pntsetup"
chmod +x "$STAGE/pocketnt" "$STAGE/pntsetup"

# Build the native X11 desktop window frontend when libX11 headers are available.
if [ -f /usr/include/X11/Xlib.h ]; then
    "${CXX:-clang++}" -std=c++20 -O2 -Wall -Wextra -fno-rtti linux/pntwindow.cpp -o "$STAGE/pntwindow" -lX11
    chmod +x "$STAGE/pntwindow"
    echo "[linux] built $STAGE/pntwindow"
else
    echo "[linux] note: libX11 headers not found; skipping pntwindow" >&2
fi

cp scripts/local/tzdata.py scripts/local/adb "$STAGE/scripts/local/"
cp scripts/test_local.sh scripts/test_device.sh scripts/run_linux_x64.sh "$STAGE/scripts/"
chmod +x "$STAGE/scripts/local/tzdata.py" "$STAGE/scripts/local/adb" "$STAGE/scripts/test_local.sh" "$STAGE/scripts/test_device.sh" "$STAGE/scripts/run_linux_x64.sh"

cp docker/Dockerfile docker/docker-compose.yml docker/entrypoint.sh "$STAGE/docker/"
chmod +x "$STAGE/docker/entrypoint.sh"
cp docs/linux-docker.md "$STAGE/README.md"

cat > "$STAGE/run.sh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
if [ ! -f /system/usr/share/zoneinfo/tzdata ]; then
    echo "[pocketnt] note: /system/usr/share/zoneinfo/tzdata not found; run: sudo $DIR/scripts/local/tzdata.py /system/usr/share/zoneinfo/tzdata" >&2
fi
if [ -r /proc/sys/kernel/yama/ptrace_scope ] && [ "$(cat /proc/sys/kernel/yama/ptrace_scope)" != "0" ]; then
    echo "[pocketnt] note: kernel.yama.ptrace_scope != 0; child processes need: sudo sysctl -w kernel.yama.ptrace_scope=0" >&2
fi
exec "$DIR/pocketnt" "$@"
EOF
chmod +x "$STAGE/run.sh"

(cd "$OUT_DIR" && tar -czf "$PKG_NAME.tar.gz" "$PKG_NAME" && sha256sum "$PKG_NAME.tar.gz" > SHA256SUMS)
echo "[linux] built $OUT_DIR/$PKG_NAME.tar.gz"
