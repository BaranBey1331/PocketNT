# Running PocketNT's NT kernel on Linux with Docker

PocketNT's `pocketnt` NT kernel is already a single static ARM64 binary with no Android runtime dependencies. This Docker setup builds that same `pocketnt` binary and `pntsetup` on ARM64 Linux so kernel changes and guest tests can be iterated on without a phone.

> **Clean room:** No Windows files are ever included in the Docker image. Mount your own prepared `rootfs/` directory at `/work`.

## Build

On an ARM64 Linux machine (or with Docker Buildx / QEMU on x86_64):

```bash
docker build -f docker/Dockerfile -t pocketnt-linux .
```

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
  -v /path/to/pnt:/work \
  pocketnt-linux test
```

Run specific tests:

```bash
docker run --rm --platform linux/arm64 \
  --cap-add=SYS_PTRACE --cap-add=SYS_NICE \
  --security-opt seccomp=unconfined \
  -v /path/to/pnt:/work \
  pocketnt-linux test basic files process
```

## Run a Windows program directly

```bash
docker run --rm --platform linux/arm64 \
  --cap-add=SYS_PTRACE --security-opt seccomp=unconfined \
  -v /path/to/pnt:/work \
  pocketnt-linux run --root /work/rootfs C:\\Windows\\System32\\cmd.exe
```

## Known Linux-vs-Android differences (help wanted)

- Android-only daemons (`pntgpu`, `pntvk`, `pntgl`, `pntsound`) are skipped when building without `ANDROID`.
- GPU, sound, and ICMP network guest tests remain excluded in `scripts/test_local.sh`.
- Host display output (e.g. X11/Wayland/headless BMP viewer) and native Linux Vulkan/EGL backends are not wired yet.
