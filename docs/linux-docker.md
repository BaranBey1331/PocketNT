# Running PocketNT's NT kernel on Linux with Docker

PocketNT's `pocketnt` NT kernel is already a single static ARM64 binary with no Android runtime dependencies. This Docker setup builds that same `pocketnt` binary and `pntsetup` on ARM64 Linux — alongside a preinstalled **native ARM64 Firefox** (`.deb` from Mozilla's APT repo, avoiding Ubuntu's Snap stub) — so kernel work, guest tests, and browser checks can run without a phone.

> **Clean room:** No Windows files are ever included in the Docker image. Mount your own prepared `rootfs/` directory at `/work`.

## Standalone ARM64 Linux release (no Docker required)

PocketNT also builds a standalone static tarball (`pocketnt-linux-arm64.tar.gz`) via `.github/workflows/linux-release.yml` or locally on ARM64 Linux:

```bash
./scripts/build_linux.sh
```

After extracting `pocketnt-linux-arm64.tar.gz`:

```bash
sudo ./scripts/local/tzdata.py /system/usr/share/zoneinfo/tzdata
sudo sysctl -w kernel.yama.ptrace_scope=0
./run.sh --root /path/to/rootfs C:\\Windows\\System32\\cmd.exe
```

## Build with Docker

On an ARM64 Linux machine (or with Docker Buildx / QEMU on x86_64):

```bash
docker build -f docker/Dockerfile -t pocketnt-linux .
# Optional: omit preinstalled native Firefox for a smaller headless image
docker build -f docker/Dockerfile --build-arg INSTALL_FIREFOX=0 -t pocketnt-linux-slim .
```

The builder compiles the exact same `kernel/` source tree with `-O3 -DNDEBUG -fomit-frame-pointer -pipe -fuse-ld=lld --parallel "$(nproc)"`.

## Performance defaults

`docker/docker-compose.yml` configures:
- `shm_size: "1g"` (avoids Docker's 64 MB `/dev/shm` default that crashes Firefox / multi-process tabs)
- `ulimits.nofile: 65536` and `ulimits.memlock: -1` (prevents descriptor/lock limits under heavy workloads)
- `tmpfs` at `/tmp` (`512m`) for fast scratch I/O

## Run guest tests

First ensure the host permits ptrace between sibling/child processes (required by `pocketnt` to start Windows child processes):

```bash
sudo sysctl -w kernel.yama.ptrace_scope=0
```

Then run the guest test suite (`scripts/test_local.sh`) against your mounted `/work/rootfs`:

```bash
docker run --rm --platform linux/arm64 \
  --cap-add=SYS_PTRACE --cap-add=SYS_NICE \
  --security-opt seccomp=unconfined \
  --shm-size=1g \
  -v /path/to/pnt:/work \
  pocketnt-linux test
```

## Run native Firefox

With a host X11 display:

```bash
docker run --rm --platform linux/arm64 \
  --shm-size=1g \
  -e DISPLAY="$DISPLAY" \
  -v /tmp/.X11-unix:/tmp/.X11-unix:ro \
  -v /path/to/pnt:/work \
  pocketnt-linux firefox
```

Without a display, `entrypoint.sh` automatically falls back to `xvfb-run -a firefox`. Profiles persist under `/work/firefox-profile`.

## Run a Windows program directly

```bash
docker run --rm --platform linux/arm64 \
  --cap-add=SYS_PTRACE --security-opt seccomp=unconfined \
  --shm-size=1g \
  -v /path/to/pnt:/work \
  pocketnt-linux run --root /work/rootfs C:\\Windows\\System32\\cmd.exe
```

## Known Linux-vs-Android differences (help wanted)

- Android-only daemons (`pntgpu`, `pntvk`, `pntgl`, `pntsound`) are skipped when building without `ANDROID`.
- GPU, sound, and ICMP network guest tests remain excluded in `scripts/test_local.sh`.
- Host display output for `pocketnt` windows (X11/Wayland) and native Linux Vulkan/EGL backends are not wired yet.
