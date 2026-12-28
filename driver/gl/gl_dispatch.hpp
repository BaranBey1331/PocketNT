// Protocol validation, honest desktop OpenGL 3.2+ capability mapping, and command dispatcher
// for pntgl. Shared between Android's native libEGL/libGLESv3 daemon and unit tests.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../common/gl_protocol.hpp"

namespace pntgl {

// Native GL backend implemented by Android's libEGL/libGLESv3 daemon (or a fake in unit tests).
class GlBackend {
public:
    virtual ~GlBackend() = default;

    virtual proto::Status get_caps(proto::CapsResponse& out) = 0;
    virtual proto::Status create_context(const proto::CreateContextRequest& req, uint32_t& out_ctx) = 0;
    virtual proto::Status destroy_context(uint32_t ctx) = 0;
    virtual proto::Status make_current(uint32_t ctx) = 0;
    virtual uint32_t get_error() = 0;

    virtual void viewport(int32_t x, int32_t y, int32_t w, int32_t h) = 0;
    virtual void clear_color(float r, float g, float b, float a) = 0;
    virtual void clear(uint32_t mask) = 0;
    virtual void finish() = 0;
    virtual void flush() = 0;

    virtual uint32_t create_shader(uint32_t shader_type) = 0;
    virtual void delete_shader(uint32_t shader) = 0;
    virtual proto::Status shader_source(uint32_t shader, const char* src, size_t len) = 0;
    virtual proto::Status compile_shader(uint32_t shader) = 0;

    virtual uint32_t create_program() = 0;
    virtual void delete_program(uint32_t program) = 0;
    virtual void attach_shader(uint32_t program, uint32_t shader) = 0;
    virtual proto::Status link_program(uint32_t program) = 0;
    virtual void use_program(uint32_t program) = 0;

    virtual uint32_t gen_buffer() = 0;
    virtual void delete_buffer(uint32_t buf) = 0;
    virtual void bind_buffer(uint32_t target, uint32_t buf) = 0;
    virtual proto::Status buffer_data(uint32_t target, uint32_t usage, const void* data, size_t len) = 0;

    virtual uint32_t gen_vertex_array() = 0;
    virtual void delete_vertex_array(uint32_t vao) = 0;
    virtual void bind_vertex_array(uint32_t vao) = 0;
    virtual void enable_vertex_attrib_array(uint32_t index) = 0;
    virtual void vertex_attrib_pointer(const proto::VertexAttribPointerRequest& req) = 0;

    virtual void draw_arrays(uint32_t mode, int32_t first, int32_t count) = 0;
    virtual void draw_elements(uint32_t mode, int32_t count, uint32_t type, uint32_t offset) = 0;
    virtual proto::Status read_pixels(const proto::ReadPixelsRequest& req, std::vector<uint8_t>& out_rgba) = 0;
};

// Validates a raw command packet header against protocol magic, version, length, and opcode minimums.
// Returns proto::Status::Ok when valid, or an explicit error status otherwise.
proto::Status validate_command(const void* data, size_t size);

// Validates, decodes, and executes one framed PTGL command against `backend`, writing the framed
// response (ResponseHeader + optional body) into `out_resp`.
proto::Status dispatch_command(const void* req, size_t req_size, GlBackend& backend,
                               std::vector<uint8_t>& out_resp);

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
