# Multi-stage ARM64 Linux build for PocketNT's shared static NT kernel (`pocketnt`) and `pntsetup`,
# paired with native ARM64 Firefox (from Mozilla's APT repo, avoiding Ubuntu's snap stub).
# No Windows files are ever copied or baked into this image; mount your own rootfs/ at /work.
FROM --platform=linux/arm64 ubuntu:24.04 AS builder

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates \
    clang \
    cmake \
    libx11-dev \
    lld \
    ninja-build \
    python3 \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY kernel/ kernel/
COPY setup/ setup/
COPY driver/ driver/
COPY linux/ linux/

RUN cmake -S kernel -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_ASM_COMPILER=clang \
    -DCMAKE_CXX_FLAGS_RELEASE="-O3 -DNDEBUG -fomit-frame-pointer -pipe" \
    -DCMAKE_EXE_LINKER_FLAGS_RELEASE="-fuse-ld=lld" \
    && cmake --build build --target pocketnt pntsetup --parallel "$(nproc)" \
    && clang++ -std=c++20 -O2 -Wall -Wextra -fno-rtti linux/pntwindow.cpp -o build/pntwindow -lX11

FROM --platform=linux/arm64 ubuntu:24.04 AS runtime

ARG INSTALL_FIREFOX=1

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates \
    dbus-x11 \
    fonts-liberation \
    fonts-noto-core \
    libasound2t64 \
    libgtk-3-0t64 \
    libx11-xcb1 \
    python3 \
    tzdata \
    xvfb \
    && if [ "$INSTALL_FIREFOX" = "1" ]; then \
        DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends curl gnupg \
        && install -d -m 0755 /etc/apt/keyrings \
        && curl -fsSL https://packages.mozilla.org/apt/repo-signing-key.gpg \
            | gpg --dearmor -o /etc/apt/keyrings/packages.mozilla.org.gpg \
        && echo "deb [signed-by=/etc/apt/keyrings/packages.mozilla.org.gpg] https://packages.mozilla.org/apt mozilla main" \
            > /etc/apt/sources.list.d/mozilla.list \
        && printf "Package: *\nPin: origin packages.mozilla.org\nPin-Priority: 1000\n" \
            > /etc/apt/preferences.d/mozilla \
        && apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends firefox \
        && apt-get purge -y --auto-remove curl gnupg; \
    fi \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /opt/pocketnt
COPY --from=builder /src/build/pocketnt /opt/pocketnt/pocketnt
COPY --from=builder /src/build/pntsetup /opt/pocketnt/pntsetup
COPY --from=builder /src/build/pntwindow /opt/pocketnt/pntwindow
COPY scripts/ /opt/pocketnt/scripts/
COPY tests/guest/ /opt/pocketnt/tests/guest/
COPY docker/entrypoint.sh /opt/pocketnt/entrypoint.sh

# Match the tzdata layout expected by the static kernel C library.
RUN python3 /opt/pocketnt/scripts/local/tzdata.py /system/usr/share/zoneinfo/tzdata \
    && chmod +x /opt/pocketnt/entrypoint.sh /opt/pocketnt/pocketnt /opt/pocketnt/pntsetup /opt/pocketnt/pntwindow

ENV PNT_DIR=/work \
    MOZ_ENABLE_WAYLAND=1 \
    MOZ_DISABLE_CONTENT_SANDBOX=0
VOLUME ["/work"]

ENTRYPOINT ["/opt/pocketnt/entrypoint.sh"]
CMD ["shell"]
