#include "../common/gl_shm.hpp"

#include <cstring>

namespace pntgl::shm {

bool frame_bytes(int32_t width, int32_t height, uint64_t& out_bytes) {
    out_bytes = 0;
    if (width <= 0 || height <= 0 || width > kMaxWidth || height > kMaxHeight) {
        return false;
    }
    const uint64_t bytes = static_cast<uint64_t>(width) * static_cast<uint64_t>(height) * 4u;
    if (bytes == 0 || bytes > kMaxFrameBytes) {
        return false;
    }
    out_bytes = bytes;
    return true;
}

bool write_frame(void* shm_base, size_t shm_size, int32_t width, int32_t height, PixelFormat format,
                 const void* pixels, size_t pixel_bytes, uint32_t serial) {
    uint64_t bytes = 0;
    if (!shm_base || !pixels || !frame_bytes(width, height, bytes)) return false;
    if (pixel_bytes != bytes || shm_size < sizeof(FrameHeader) + bytes) return false;

    auto* dst = static_cast<uint8_t*>(shm_base);
    std::memcpy(dst + sizeof(FrameHeader), pixels, static_cast<size_t>(bytes));

    FrameHeader hdr{};
    hdr.magic = kShmMagic;
    hdr.version = kShmVersion;
    hdr.width = width;
    hdr.height = height;
    hdr.stride = static_cast<uint32_t>(width) * 4u;
    hdr.format = format;
    hdr.serial = serial;
    hdr.data_size = static_cast<uint32_t>(bytes);
    std::memcpy(dst, &hdr, sizeof(hdr));
    return true;
}

bool read_frame(const void* shm_base, size_t shm_size, bool convert_to_bgra, int32_t& out_width,
                int32_t& out_height, uint32_t& out_serial, void* out_pixels, size_t out_capacity) {
    if (!shm_base || !out_pixels || shm_size < sizeof(FrameHeader)) return false;
    FrameHeader hdr{};
    std::memcpy(&hdr, shm_base, sizeof(hdr));
    if (hdr.magic != kShmMagic || hdr.version != kShmVersion) return false;

    uint64_t bytes = 0;
    if (!frame_bytes(hdr.width, hdr.height, bytes)) return false;
    if (hdr.data_size != bytes || hdr.stride != static_cast<uint32_t>(hdr.width) * 4u) return false;
    if (shm_size < sizeof(FrameHeader) + bytes || out_capacity < bytes) return false;

    const auto* src = static_cast<const uint8_t*>(shm_base) + sizeof(FrameHeader);
    auto* dst = static_cast<uint8_t*>(out_pixels);
    std::memcpy(dst, src, static_cast<size_t>(bytes));
    if (convert_to_bgra && hdr.format == PixelFormat::RGBA8) {
        for (size_t i = 0; i + 3 < bytes; i += 4) {
            const uint8_t r = dst[i];
            dst[i] = dst[i + 2];
            dst[i + 2] = r;
        }
    }
    out_width = hdr.width;
    out_height = hdr.height;
    out_serial = hdr.serial;
    return true;
}

}  // namespace pntgl::shm
