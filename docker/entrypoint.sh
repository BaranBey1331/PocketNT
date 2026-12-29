#!/usr/bin/env bash
set -euo pipefail

PNT_ROOT=/opt/pocketnt
export PNT_DIR="${PNT_DIR:-/work}"

warn_host_limits() {
    if [ -r /proc/sys/kernel/yama/ptrace_scope ]; then
        local scope
        scope=$(cat /proc/sys/kernel/yama/ptrace_scope || echo 1)
        if [ "$scope" != "0" ]; then
            echo "[docker] warning: kernel.yama.ptrace_scope=$scope (spawning child Windows processes needs 0 on the host)" >&2
        fi
    fi
    if [ -d /dev/shm ]; then
        local shm_mb
        shm_mb=$(df -Pm /dev/shm | awk 'NR==2 {print $2}' || echo 0)
        if [ "${shm_mb:-0}" -lt 256 ]; then
            echo "[docker] warning: /dev/shm is only ${shm_mb}MB; pass --shm-size=1g for better Firefox and multi-process performance" >&2
        fi
    fi
}

cmd="${1:-shell}"
shift || true

case "$cmd" in
    test)
        warn_host_limits
        if [ ! -d "$PNT_DIR/rootfs" ]; then
            echo "[docker] error: $PNT_DIR/rootfs not found. Mount a prepared Windows rootfs at /work." >&2
            exit 2
        fi
        ln -sf "$PNT_ROOT/pocketnt" "$PNT_DIR/pocketnt" 2>/dev/null || cp -f "$PNT_ROOT/pocketnt" "$PNT_DIR/pocketnt"
        cd "$PNT_ROOT"
        exec ./scripts/test_local.sh "$@"
        ;;
    run)
        warn_host_limits
        exec "$PNT_ROOT/pocketnt" "$@"
        ;;
    desktop)
        warn_host_limits
        exec "$PNT_ROOT/pntwindow" --pocketnt "$PNT_ROOT/pocketnt" "$@"
        ;;
    firefox)
        warn_host_limits
        mkdir -p "$PNT_DIR/firefox-profile"
        if [ -n "${DISPLAY:-}" ] || [ -n "${WAYLAND_DISPLAY:-}" ]; then
            exec firefox --profile "$PNT_DIR/firefox-profile" "$@"
        else
            echo "[docker] no DISPLAY/WAYLAND_DISPLAY set; launching headless via xvfb-run" >&2
            exec xvfb-run -a firefox --profile "$PNT_DIR/firefox-profile" "$@"
        fi
        ;;
    setup)
        exec "$PNT_ROOT/pntsetup" "$@"
        ;;
    shell)
        echo "[docker] PocketNT Linux NT kernel ready at $PNT_ROOT/pocketnt (PNT_DIR=$PNT_DIR)"
        echo "[docker] Native Firefox ready: $(firefox --version 2>/dev/null || echo 'not found')"
        exec /bin/bash "$@"
        ;;
    *)
        exec "$cmd" "$@"
        ;;
esac
