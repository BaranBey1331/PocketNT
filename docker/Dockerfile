# Multi-stage ARM64 Linux build for PocketNT's shared static NT kernel (`pocketnt`) and `pntsetup`.
# No Windows files are ever copied or baked into this image; mount your own rootfs/ at /work.
FROM --platform=linux/arm64 ubuntu:24.04 AS builder

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates \
    clang \
    cmake \
    lld \
    ninja-build \
    python3 \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY kernel/ kernel/
COPY setup/ setup/
COPY driver/ driver/

RUN cmake -S kernel -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_ASM_COMPILER=clang \
    && cmake --build build --target pocketnt pntsetup

FROM --platform=linux/arm64 ubuntu:24.04 AS runtime

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates \
    python3 \
    tzdata \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /opt/pocketnt
COPY --from=builder /src/build/pocketnt /opt/pocketnt/pocketnt
COPY --from=builder /src/build/pntsetup /opt/pocketnt/pntsetup
COPY scripts/ /opt/pocketnt/scripts/
COPY tests/guest/ /opt/pocketnt/tests/guest/
COPY docker/entrypoint.sh /opt/pocketnt/entrypoint.sh

# Match the tzdata layout expected by the static kernel C library.
RUN python3 /opt/pocketnt/scripts/local/tzdata.py /system/usr/share/zoneinfo/tzdata \
    && chmod +x /opt/pocketnt/entrypoint.sh /opt/pocketnt/pocketnt /opt/pocketnt/pntsetup

ENV PNT_DIR=/work
VOLUME ["/work"]

ENTRYPOINT ["/opt/pocketnt/entrypoint.sh"]
CMD ["shell"]
