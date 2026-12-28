// Shared-memory (memfd / DIB) frame header for OpenGL SwapBuffers above the 64 KiB PTGL pipe cap.
// Allows full-window frames (720p, 1080p, up to 4K) to move between `pntgl --serve` and Windows
// `pntgl.dll` / `opengl32` without overflowing the framed command pipe.
#pragma once

#include <cstddef>
#include <cstdint>

namespace pntgl::shm {

constexpr uint32_t kShmMagic = 0x48534C47u;  // "GLSH" little-endian
constexpr uint32_t kShmVersion = 1u;
constexpr int32_t kMaxWidth = 3840;
constexpr int32_t kMaxHeight = 2160;
constexpr uint64_t kMaxFrameBytes = static_cast<uint64_t>(kMaxWidth) * static_cast<uint64_t>(kMaxHeight) * 4u;

enum class PixelFormat : uint32_t {
    RGBA8 = 1,
    BGRA8 = 2,
};

struct FrameHeader {
    uint32_t magic;
    uint32_t version;
    int32_t width;
    int32_t height;
    uint32_t stride;      // bytes per row (width * 4)
    PixelFormat format;
    uint32_t serial;      // monotonically incremented after pixels are written
    uint32_t data_size;   // width * height * 4
};
static_assert(sizeof(FrameHeader) == 32);

// Overflow-safe frame byte-size calculation with 4K upper bound.
bool frame_bytes(int32_t width, int32_t height, uint64_t& out_bytes);

// Writes a validated RGBA8/BGRA8 frame into a pre-mapped shared-memory buffer (`shm_size >= 32 + bytes`)
// and publishes `serial` with release semantics.
bool write_frame(void* shm_base, size_t shm_size, int32_t width, int32_t height, PixelFormat format,
                 const void* pixels, size_t pixel_bytes, uint32_t serial);

// Validates and copies the latest published frame from shared memory into `out_pixels`.
// Converts RGBA8 -> BGRA8 when `convert_to_bgra` is true (for Windows 32-bit DIB presentation).
bool read_frame(const void* shm_base, size_t shm_size, bool convert_to_bgra, int32_t& out_width,
                int32_t& out_height, uint32_t& out_serial, void* out_pixels, size_t out_capacity);

}  // namespace pntgl::shm
