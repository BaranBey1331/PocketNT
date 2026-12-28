// Portable client-side PTGL bridge used by Windows pntgl.dll (and host tests)
// to forward OpenGL 3.2+ / WGL calls to Android's native libEGL/libGLESv3 daemon.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "../common/gl_protocol.hpp"

namespace pntgl {

// Sends one framed PTGL command and fills `resp` with the framed response.
// Returns true on transport success, false if the daemon is unavailable or lost.
using TransportFn = std::function<bool(const void* req, size_t req_size, std::vector<uint8_t>& resp)>;

class GlClient {
public:
    explicit GlClient(TransportFn transport);

    bool valid() const { return static_cast<bool>(transport_); }

    bool ping();
    bool get_caps(proto::CapsResponse& out);
    bool create_context(int32_t major, int32_t minor, uint32_t profile_mask, uint32_t width, uint32_t height,
                        uint32_t& out_ctx);
    bool destroy_context(uint32_t ctx);
    bool make_current(uint32_t ctx);
    uint32_t get_error();

    bool viewport(int32_t x, int32_t y, int32_t w, int32_t h);
    bool clear_color(float r, float g, float b, float a);
    bool clear(uint32_t mask);
    bool finish();
    bool flush();

    uint32_t create_shader(uint32_t shader_type);
    bool delete_shader(uint32_t shader);
    bool shader_source(uint32_t shader, const char* src, size_t len);
    bool compile_shader(uint32_t shader);

    uint32_t create_program();
    bool delete_program(uint32_t program);
    bool attach_shader(uint32_t program, uint32_t shader);
    bool link_program(uint32_t program);
    bool use_program(uint32_t program);

    uint32_t gen_buffer();
    bool delete_buffer(uint32_t buf);
    bool bind_buffer(uint32_t target, uint32_t buf);
    bool buffer_data(uint32_t target, uint32_t usage, const void* data, size_t len);

    uint32_t gen_vertex_array();
    bool delete_vertex_array(uint32_t vao);
    bool bind_vertex_array(uint32_t vao);
    bool enable_vertex_attrib_array(uint32_t index);
    bool vertex_attrib_pointer(uint32_t index, int32_t size, uint32_t type, uint32_t normalized, int32_t stride,
                               uint32_t offset);

    bool draw_arrays(uint32_t mode, int32_t first, int32_t count);
    bool draw_elements(uint32_t mode, int32_t count, uint32_t type, uint32_t offset);
    bool read_pixels(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t format, uint32_t type,
                     std::vector<uint8_t>& out_rgba);

    bool get_string(uint32_t name, std::string& out);
    bool get_integerv(uint32_t pname, int32_t& out);
    bool enable(uint32_t cap);
    bool disable(uint32_t cap);
    bool depth_func(uint32_t func);
    bool blend_func(uint32_t sfactor, uint32_t dfactor);

    uint32_t gen_texture();
    bool delete_texture(uint32_t tex);
    bool bind_texture(uint32_t target, uint32_t tex);
    bool active_texture(uint32_t unit);
    bool tex_parameteri(uint32_t target, uint32_t pname, int32_t param);
    bool tex_image_2d(uint32_t target, int32_t level, int32_t internal_format, int32_t width, int32_t height,
                      uint32_t format, uint32_t type, const void* pixels, size_t len);

    int32_t get_uniform_location(uint32_t program, const char* name);
    bool uniform1i(int32_t loc, int32_t v0);
    bool uniform1f(int32_t loc, float v0);
    bool uniform4f(int32_t loc, float v0, float v1, float v2, float v3);
    bool uniform_matrix4fv(int32_t loc, bool transpose, const float m[16]);
    uint32_t get_uniform_block_index(uint32_t program, const char* name);
    bool uniform_block_binding(uint32_t program, uint32_t block_index, uint32_t binding);
    bool bind_buffer_base(uint32_t target, uint32_t index, uint32_t buffer);

    uint32_t gen_framebuffer();
    bool delete_framebuffer(uint32_t fb);
    bool bind_framebuffer(uint32_t target, uint32_t fb);
    bool framebuffer_texture_2d(uint32_t target, uint32_t attachment, uint32_t textarget, uint32_t texture,
                                int32_t level);

    bool swap_buffers(int32_t width, int32_t height, std::vector<uint8_t>& out_rgba);

    uint32_t current_context() const { return current_ctx_; }

private:
    proto::Status send(const void* req, size_t req_size, std::vector<uint8_t>& resp);
    bool send_simple(proto::Op op);
    bool send_handle(proto::Op op, uint32_t handle, uint32_t arg0, uint32_t* out_handle);

    TransportFn transport_;
    uint32_t current_ctx_ = 0;
};

}  // namespace pntgl
