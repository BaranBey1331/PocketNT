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

    uint32_t current_context() const { return current_ctx_; }

private:
    proto::Status send(const void* req, size_t req_size, std::vector<uint8_t>& resp);
    bool send_simple(proto::Op op);
    bool send_handle(proto::Op op, uint32_t handle, uint32_t arg0, uint32_t* out_handle);

    TransportFn transport_;
    uint32_t current_ctx_ = 0;
};

}  // namespace pntgl
