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
    setup)
        exec "$PNT_ROOT/pntsetup" "$@"
        ;;
    shell)
        echo "[docker] PocketNT Linux NT kernel ready at $PNT_ROOT/pocketnt (PNT_DIR=$PNT_DIR)"
        exec /bin/bash "$@"
        ;;
    *)
        exec "$cmd" "$@"
        ;;
esac
