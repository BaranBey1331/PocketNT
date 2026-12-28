#include "gl_client.hpp"

#include <cstring>
#include <utility>

namespace pntgl {

GlClient::GlClient(TransportFn transport) : transport_(std::move(transport)) {}

proto::Status GlClient::send(const void* req, size_t req_size, std::vector<uint8_t>& resp) {
    if (!transport_ || !req || req_size < sizeof(proto::CommandHeader)) {
        return proto::Status::DeviceLost;
    }
    resp.clear();
    if (!transport_(req, req_size, resp) || resp.size() < sizeof(proto::ResponseHeader)) {
        return proto::Status::DeviceLost;
    }
    proto::ResponseHeader hdr{};
    std::memcpy(&hdr, resp.data(), sizeof(hdr));
    if (hdr.magic != proto::kMagic || hdr.version != proto::kVersion || hdr.size > resp.size()) {
        return proto::Status::DeviceLost;
    }
    return hdr.status;
}

bool GlClient::send_simple(proto::Op op) {
    proto::CommandHeader req{proto::kMagic, proto::kVersion, op, sizeof(proto::CommandHeader), current_ctx_, 0};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::send_handle(proto::Op op, uint32_t handle, uint32_t arg0, uint32_t* out_handle) {
    proto::HandleRequest req{{proto::kMagic, proto::kVersion, op, sizeof(proto::HandleRequest), current_ctx_, 0},
                             handle,
                             arg0};
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok) return false;
    if (out_handle) {
        if (resp.size() < sizeof(proto::HandleResponse)) return false;
        proto::HandleResponse hr{};
        std::memcpy(&hr, resp.data(), sizeof(hr));
        *out_handle = hr.handle;
    }
    return true;
}

bool GlClient::ping() { return send_simple(proto::Op::Ping); }

bool GlClient::get_caps(proto::CapsResponse& out) {
    proto::CommandHeader req{proto::kMagic, proto::kVersion, proto::Op::GetCaps, sizeof(proto::CommandHeader),
                             current_ctx_, 0};
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok || resp.size() < sizeof(proto::CapsResponse)) {
        return false;
    }
    std::memcpy(&out, resp.data(), sizeof(out));
    return true;
}

bool GlClient::create_context(int32_t major, int32_t minor, uint32_t profile_mask, uint32_t width, uint32_t height,
                              uint32_t& out_ctx) {
    proto::CreateContextRequest req{};
    req.hdr = {proto::kMagic, proto::kVersion, proto::Op::CreateContext, sizeof(req), 0, 0};
    req.req_major = major;
    req.req_minor = minor;
    req.profile_mask = profile_mask;
    req.width = width;
    req.height = height;
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok || resp.size() < sizeof(proto::HandleResponse)) {
        return false;
    }
    proto::HandleResponse hr{};
    std::memcpy(&hr, resp.data(), sizeof(hr));
    out_ctx = hr.handle;
    return out_ctx != 0;
}

bool GlClient::destroy_context(uint32_t ctx) {
    const bool ok = send_handle(proto::Op::DestroyContext, ctx, 0, nullptr);
    if (ok && current_ctx_ == ctx) current_ctx_ = 0;
    return ok;
}

bool GlClient::make_current(uint32_t ctx) {
    const bool ok = send_handle(proto::Op::MakeCurrent, ctx, 0, nullptr);
    if (ok) current_ctx_ = ctx;
    return ok;
}

uint32_t GlClient::get_error() {
    proto::CommandHeader req{proto::kMagic, proto::kVersion, proto::Op::GetError, sizeof(proto::CommandHeader),
                             current_ctx_, 0};
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok || resp.size() < sizeof(proto::HandleResponse)) {
        return 0x0502u;  // GL_INVALID_OPERATION
    }
    proto::HandleResponse hr{};
    std::memcpy(&hr, resp.data(), sizeof(hr));
    return hr.handle;
}

bool GlClient::viewport(int32_t x, int32_t y, int32_t w, int32_t h) {
    proto::ViewportRequest req{{proto::kMagic, proto::kVersion, proto::Op::Viewport, sizeof(req), current_ctx_, 0},
                               x, y, w, h};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::clear_color(float r, float g, float b, float a) {
    proto::ClearColorRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::ClearColor, sizeof(req), current_ctx_, 0}, r, g, b, a};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::clear(uint32_t mask) {
    proto::ClearRequest req{{proto::kMagic, proto::kVersion, proto::Op::Clear, sizeof(req), current_ctx_, 0}, mask, 0};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::finish() { return send_simple(proto::Op::Finish); }
bool GlClient::flush() { return send_simple(proto::Op::Flush); }

uint32_t GlClient::create_shader(uint32_t shader_type) {
    uint32_t sh = 0;
    return send_handle(proto::Op::CreateShader, 0, shader_type, &sh) ? sh : 0;
}

bool GlClient::delete_shader(uint32_t shader) { return send_handle(proto::Op::DeleteShader, shader, 0, nullptr); }

bool GlClient::shader_source(uint32_t shader, const char* src, size_t len) {
    if (!src || len > proto::kMaxPayloadBytes - sizeof(proto::ShaderSourceRequest)) return false;
    std::vector<uint8_t> pkt(sizeof(proto::ShaderSourceRequest) + len);
    proto::ShaderSourceRequest req{};
    req.hdr = {proto::kMagic, proto::kVersion, proto::Op::ShaderSource, static_cast<uint32_t>(pkt.size()),
               current_ctx_, 0};
    req.shader = shader;
    req.byte_length = static_cast<uint32_t>(len);
    std::memcpy(pkt.data(), &req, sizeof(req));
    if (len) std::memcpy(pkt.data() + sizeof(req), src, len);
    std::vector<uint8_t> resp;
    return send(pkt.data(), pkt.size(), resp) == proto::Status::Ok;
}

bool GlClient::compile_shader(uint32_t shader) { return send_handle(proto::Op::CompileShader, shader, 0, nullptr); }

uint32_t GlClient::create_program() {
    proto::CommandHeader req{proto::kMagic, proto::kVersion, proto::Op::CreateProgram, sizeof(req), current_ctx_, 0};
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok || resp.size() < sizeof(proto::HandleResponse)) return 0;
    proto::HandleResponse hr{};
    std::memcpy(&hr, resp.data(), sizeof(hr));
    return hr.handle;
}

bool GlClient::delete_program(uint32_t program) { return send_handle(proto::Op::DeleteProgram, program, 0, nullptr); }

bool GlClient::attach_shader(uint32_t program, uint32_t shader) {
    proto::AttachShaderRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::AttachShader, sizeof(req), current_ctx_, 0}, program, shader};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::link_program(uint32_t program) { return send_handle(proto::Op::LinkProgram, program, 0, nullptr); }
bool GlClient::use_program(uint32_t program) { return send_handle(proto::Op::UseProgram, program, 0, nullptr); }

uint32_t GlClient::gen_buffer() {
    proto::CommandHeader req{proto::kMagic, proto::kVersion, proto::Op::GenBuffers, sizeof(req), current_ctx_, 0};
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok || resp.size() < sizeof(proto::HandleResponse)) return 0;
    proto::HandleResponse hr{};
    std::memcpy(&hr, resp.data(), sizeof(hr));
    return hr.handle;
}

bool GlClient::delete_buffer(uint32_t buf) { return send_handle(proto::Op::DeleteBuffers, buf, 0, nullptr); }

bool GlClient::bind_buffer(uint32_t target, uint32_t buf) {
    return send_handle(proto::Op::BindBuffer, buf, target, nullptr);
}

bool GlClient::buffer_data(uint32_t target, uint32_t usage, const void* data, size_t len) {
    if (len > proto::kMaxPayloadBytes - sizeof(proto::BufferDataRequest)) return false;
    std::vector<uint8_t> pkt(sizeof(proto::BufferDataRequest) + len);
    proto::BufferDataRequest req{};
    req.hdr = {proto::kMagic, proto::kVersion, proto::Op::BufferData, static_cast<uint32_t>(pkt.size()),
               current_ctx_, 0};
    req.target = target;
    req.usage = usage;
    req.byte_length = static_cast<uint32_t>(len);
    std::memcpy(pkt.data(), &req, sizeof(req));
    if (len && data) std::memcpy(pkt.data() + sizeof(req), data, len);
    std::vector<uint8_t> resp;
    return send(pkt.data(), pkt.size(), resp) == proto::Status::Ok;
}

uint32_t GlClient::gen_vertex_array() {
    proto::CommandHeader req{proto::kMagic, proto::kVersion, proto::Op::GenVertexArrays, sizeof(req), current_ctx_,
                             0};
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok || resp.size() < sizeof(proto::HandleResponse)) return 0;
    proto::HandleResponse hr{};
    std::memcpy(&hr, resp.data(), sizeof(hr));
    return hr.handle;
}

bool GlClient::delete_vertex_array(uint32_t vao) {
    return send_handle(proto::Op::DeleteVertexArrays, vao, 0, nullptr);
}

bool GlClient::bind_vertex_array(uint32_t vao) { return send_handle(proto::Op::BindVertexArray, vao, 0, nullptr); }

bool GlClient::enable_vertex_attrib_array(uint32_t index) {
    return send_handle(proto::Op::EnableVertexAttribArray, index, 0, nullptr);
}

bool GlClient::vertex_attrib_pointer(uint32_t index, int32_t size, uint32_t type, uint32_t normalized, int32_t stride,
                                     uint32_t offset) {
    proto::VertexAttribPointerRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::VertexAttribPointer, sizeof(req), current_ctx_, 0},
        index,
        size,
        type,
        normalized,
        stride,
        offset};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::draw_arrays(uint32_t mode, int32_t first, int32_t count) {
    proto::DrawArraysRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::DrawArrays, sizeof(req), current_ctx_, 0}, mode, first, count, 0};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::draw_elements(uint32_t mode, int32_t count, uint32_t type, uint32_t offset) {
    proto::DrawElementsRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::DrawElements, sizeof(req), current_ctx_, 0},
        mode,
        count,
        type,
        offset};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::read_pixels(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t format, uint32_t type,
                           std::vector<uint8_t>& out_rgba) {
    out_rgba.clear();
    if (w <= 0 || h <= 0) return false;
    const uint64_t expected = static_cast<uint64_t>(w) * static_cast<uint64_t>(h) * 4u;
    if (expected > proto::kMaxPayloadBytes) return false;
    proto::ReadPixelsRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::ReadPixels, sizeof(req), current_ctx_, 0},
        x, y, w, h, format, type};
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok) return false;
    if (resp.size() < sizeof(proto::ResponseHeader) + expected) return false;
    out_rgba.assign(resp.begin() + static_cast<ptrdiff_t>(sizeof(proto::ResponseHeader)),
                    resp.begin() + static_cast<ptrdiff_t>(sizeof(proto::ResponseHeader) + expected));
    return true;
}

}  // namespace pntgl
