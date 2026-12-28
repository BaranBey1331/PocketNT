#include "gl_dispatch.hpp"

#include <cstring>

namespace pntgl {

proto::Status validate_command(const void* data, size_t size) {
    if (!data || size < sizeof(proto::CommandHeader)) {
        return proto::Status::InvalidArg;
    }
    proto::CommandHeader hdr{};
    std::memcpy(&hdr, data, sizeof(hdr));
    if (hdr.magic != proto::kMagic || hdr.version != proto::kVersion) {
        return proto::Status::InvalidArg;
    }
    const size_t min_size = proto::min_command_size(hdr.op);
    if (min_size == 0) {
        return proto::Status::InvalidOp;
    }
    if (hdr.size < min_size || hdr.size > size) {
        return proto::Status::InvalidArg;
    }
    if (hdr.size - sizeof(proto::CommandHeader) > proto::kMaxPayloadBytes) {
        return proto::Status::InvalidArg;
    }
    return proto::Status::Ok;
}

bool is_gl32_capable(int32_t gles_major, int32_t gles_minor, int32_t max_vertex_attribs, int32_t max_draw_buffers) {
    (void)gles_minor;
    return gles_major >= 3 && max_vertex_attribs >= 16 && max_draw_buffers >= 4;
}

void map_desktop_gl_version(int32_t gles_major, int32_t gles_minor, int32_t max_vertex_attribs,
                            int32_t max_draw_buffers, int32_t& out_major, int32_t& out_minor) {
    if (!is_gl32_capable(gles_major, gles_minor, max_vertex_attribs, max_draw_buffers)) {
        out_major = 0;
        out_minor = 0;
        return;
    }
    // GLES 3.0 satisfies core OpenGL 3.2/3.3 fundamentals (VAO, UBO, MRT, GLSL 300 es).
    // GLES 3.1+ satisfies compute/storage extensions used by later 3.3/4.x paths.
    out_major = 3;
    out_minor = (gles_major > 3 || gles_minor >= 1) ? 3 : 2;
}

std::string format_gl_version(const proto::CapsResponse& caps) {
    if (caps.gl_major < 3) {
        return "1.1.0 PocketNT";
    }
    return std::to_string(caps.gl_major) + "." + std::to_string(caps.gl_minor) + " Core PocketNT (GLES " +
           std::to_string(caps.gles_major) + "." + std::to_string(caps.gles_minor) + ")";
}

const char* wgl_extensions_string() {
    return "WGL_ARB_create_context WGL_ARB_create_context_profile WGL_ARB_extensions_string "
           "WGL_ARB_pixel_format";
}

}  // namespace pntgl
