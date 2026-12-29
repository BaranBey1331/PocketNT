#!/usr/bin/env bash
# Helper for running PocketNT's ARM64 Linux release/Docker image on Intel/AMD (x86_64) Linux PCs.
# PocketNT executes ARM64 Windows code directly on the CPU (no built-in x86_64 translator),
# so on x86_64 hosts it runs through Docker + QEMU user-mode binfmt (tonistiigi/binfmt).
set -euo pipefail

arch="$(uname -m)"
if [ "$arch" = "x86_64" ] || [ "$arch" = "amd64" ]; then
    echo "[linux-x64] x86_64 host detected — enabling ARM64 binfmt emulation via Docker (requires privileged once)..."
    docker run --privileged --rm tonistiigi/binfmt --install arm64
fi

PNT_DIR="${PNT_DIR:-$PWD/pnt}"
IMAGE="${IMAGE:-pocketnt-linux}"
mkdir -p "$PNT_DIR"

exec docker run --rm --platform linux/arm64 \
    --cap-add=SYS_PTRACE --cap-add=SYS_NICE \
    --security-opt seccomp=unconfined \
    --shm-size=1g \
    -e DISPLAY="${DISPLAY:-}" \
    -e WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-}" \
    -v /tmp/.X11-unix:/tmp/.X11-unix:ro \
    -v "$PNT_DIR:/work" \
    "$IMAGE" "$@"
