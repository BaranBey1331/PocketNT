// Protocol validation and honest desktop OpenGL 3.2+ capability mapping for pntgl.
// Shared between the Android daemon and the upcoming Windows WGL / OpenGL ICD client.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "../common/gl_protocol.hpp"

namespace pntgl {

// Validates a raw command packet header against protocol magic, version, length, and opcode minimums.
// Returns proto::Status::Ok when valid, or an explicit error status otherwise.
proto::Status validate_command(const void* data, size_t size);

// Returns true only when the host OpenGL ES device genuinely meets OpenGL 3.2 core minimums
// (GLES >= 3.0, >= 16 vertex attributes, >= 4 draw buffers).
bool is_gl32_capable(int32_t gles_major, int32_t gles_minor, int32_t max_vertex_attribs, int32_t max_draw_buffers);

// Maps host OpenGL ES version + limits to an honest desktop OpenGL version pair.
// Never advertises OpenGL 3.2+ when the host cannot back it.
void map_desktop_gl_version(int32_t gles_major, int32_t gles_minor, int32_t max_vertex_attribs,
                            int32_t max_draw_buffers, int32_t& out_major, int32_t& out_minor);

// Formats a desktop GL_VERSION string from mapped caps (e.g. "3.3 Core PocketNT").
std::string format_gl_version(const proto::CapsResponse& caps);

// Returns the WGL extension string advertised once the WGL ICD bridge is active.
const char* wgl_extensions_string();

}  // namespace pntgl
