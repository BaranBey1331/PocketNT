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

bool GlClient::get_string(uint32_t name, std::string& out) {
    out.clear();
    proto::HandleRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::GetString, sizeof(req), current_ctx_, 0}, 0, name};
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok) return false;
    proto::ResponseHeader hdr{};
    std::memcpy(&hdr, resp.data(), sizeof(hdr));
    const size_t len = hdr.size - sizeof(hdr);
    if (len) out.assign(reinterpret_cast<const char*>(resp.data() + sizeof(hdr)), len);
    return true;
}

bool GlClient::get_integerv(uint32_t pname, int32_t& out) {
    uint32_t raw = 0;
    if (!send_handle(proto::Op::GetIntegerv, 0, pname, &raw)) return false;
    out = static_cast<int32_t>(raw);
    return true;
}

bool GlClient::enable(uint32_t cap) { return send_handle(proto::Op::Enable, 0, cap, nullptr); }
bool GlClient::disable(uint32_t cap) { return send_handle(proto::Op::Disable, 0, cap, nullptr); }
bool GlClient::depth_func(uint32_t func) { return send_handle(proto::Op::DepthFunc, 0, func, nullptr); }

bool GlClient::blend_func(uint32_t sfactor, uint32_t dfactor) {
    proto::BlendFuncRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::BlendFunc, sizeof(req), current_ctx_, 0}, sfactor, dfactor};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

uint32_t GlClient::gen_texture() {
    proto::CommandHeader req{proto::kMagic, proto::kVersion, proto::Op::GenTextures, sizeof(req), current_ctx_, 0};
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok || resp.size() < sizeof(proto::HandleResponse)) return 0;
    proto::HandleResponse hr{};
    std::memcpy(&hr, resp.data(), sizeof(hr));
    return hr.handle;
}

bool GlClient::delete_texture(uint32_t tex) { return send_handle(proto::Op::DeleteTextures, tex, 0, nullptr); }
bool GlClient::bind_texture(uint32_t target, uint32_t tex) {
    return send_handle(proto::Op::BindTexture, tex, target, nullptr);
}
bool GlClient::active_texture(uint32_t unit) { return send_handle(proto::Op::ActiveTexture, 0, unit, nullptr); }

bool GlClient::tex_parameteri(uint32_t target, uint32_t pname, int32_t param) {
    proto::TexParameteriRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::TexParameteri, sizeof(req), current_ctx_, 0},
        target, pname, param, 0};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::tex_image_2d(uint32_t target, int32_t level, int32_t internal_format, int32_t width, int32_t height,
                            uint32_t format, uint32_t type, const void* pixels, size_t len) {
    if (width < 0 || height < 0 || len > proto::kMaxPayloadBytes - sizeof(proto::TexImage2DRequest)) return false;
    std::vector<uint8_t> pkt(sizeof(proto::TexImage2DRequest) + len);
    proto::TexImage2DRequest req{};
    req.hdr = {proto::kMagic, proto::kVersion, proto::Op::TexImage2D, static_cast<uint32_t>(pkt.size()),
               current_ctx_, 0};
    req.target = target;
    req.level = level;
    req.internal_format = internal_format;
    req.width = width;
    req.height = height;
    req.format = format;
    req.type = type;
    req.byte_length = static_cast<uint32_t>(len);
    std::memcpy(pkt.data(), &req, sizeof(req));
    if (len && pixels) std::memcpy(pkt.data() + sizeof(req), pixels, len);
    std::vector<uint8_t> resp;
    return send(pkt.data(), pkt.size(), resp) == proto::Status::Ok;
}

int32_t GlClient::get_uniform_location(uint32_t program, const char* name) {
    if (!name) return -1;
    const size_t nlen = std::strlen(name);
    if (nlen == 0 || nlen > 256u) return -1;
    std::vector<uint8_t> pkt(sizeof(proto::NameLookupRequest) + nlen);
    proto::NameLookupRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::GetUniformLocation, static_cast<uint32_t>(pkt.size()),
         current_ctx_, 0},
        program, static_cast<uint32_t>(nlen)};
    std::memcpy(pkt.data(), &req, sizeof(req));
    std::memcpy(pkt.data() + sizeof(req), name, nlen);
    std::vector<uint8_t> resp;
    if (send(pkt.data(), pkt.size(), resp) != proto::Status::Ok || resp.size() < sizeof(proto::HandleResponse)) {
        return -1;
    }
    proto::HandleResponse hr{};
    std::memcpy(&hr, resp.data(), sizeof(hr));
    return static_cast<int32_t>(hr.handle);
}

bool GlClient::uniform1i(int32_t loc, int32_t v0) {
    proto::Uniform1iRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::Uniform1i, sizeof(req), current_ctx_, 0}, loc, v0};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::uniform1f(int32_t loc, float v0) {
    proto::Uniform1fRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::Uniform1f, sizeof(req), current_ctx_, 0}, loc, v0};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::uniform4f(int32_t loc, float v0, float v1, float v2, float v3) {
    proto::Uniform4fRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::Uniform4f, sizeof(req), current_ctx_, 0}, loc, v0, v1, v2, v3, 0};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::uniform_matrix4fv(int32_t loc, bool transpose, const float m[16]) {
    if (!m) return false;
    proto::UniformMatrix4fvRequest req{};
    req.hdr = {proto::kMagic, proto::kVersion, proto::Op::UniformMatrix4fv, sizeof(req), current_ctx_, 0};
    req.location = loc;
    req.transpose = transpose ? 1u : 0u;
    std::memcpy(req.m, m, sizeof(req.m));
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

uint32_t GlClient::get_uniform_block_index(uint32_t program, const char* name) {
    if (!name) return 0xFFFFFFFFu;
    const size_t nlen = std::strlen(name);
    if (nlen == 0 || nlen > 256u) return 0xFFFFFFFFu;
    std::vector<uint8_t> pkt(sizeof(proto::NameLookupRequest) + nlen);
    proto::NameLookupRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::GetUniformBlockIndex, static_cast<uint32_t>(pkt.size()),
         current_ctx_, 0},
        program, static_cast<uint32_t>(nlen)};
    std::memcpy(pkt.data(), &req, sizeof(req));
    std::memcpy(pkt.data() + sizeof(req), name, nlen);
    std::vector<uint8_t> resp;
    if (send(pkt.data(), pkt.size(), resp) != proto::Status::Ok || resp.size() < sizeof(proto::HandleResponse)) {
        return 0xFFFFFFFFu;
    }
    proto::HandleResponse hr{};
    std::memcpy(&hr, resp.data(), sizeof(hr));
    return hr.handle;
}

bool GlClient::uniform_block_binding(uint32_t program, uint32_t block_index, uint32_t binding) {
    proto::UniformBlockBindingRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::UniformBlockBinding, sizeof(req), current_ctx_, 0},
        program, block_index, binding, 0};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::bind_buffer_base(uint32_t target, uint32_t index, uint32_t buffer) {
    proto::BindBufferBaseRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::BindBufferBase, sizeof(req), current_ctx_, 0},
        target, index, buffer, 0};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

uint32_t GlClient::gen_framebuffer() {
    proto::CommandHeader req{proto::kMagic, proto::kVersion, proto::Op::GenFramebuffers, sizeof(req), current_ctx_, 0};
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok || resp.size() < sizeof(proto::HandleResponse)) return 0;
    proto::HandleResponse hr{};
    std::memcpy(&hr, resp.data(), sizeof(hr));
    return hr.handle;
}

bool GlClient::delete_framebuffer(uint32_t fb) { return send_handle(proto::Op::DeleteFramebuffers, fb, 0, nullptr); }
bool GlClient::bind_framebuffer(uint32_t target, uint32_t fb) {
    return send_handle(proto::Op::BindFramebuffer, fb, target, nullptr);
}

bool GlClient::framebuffer_texture_2d(uint32_t target, uint32_t attachment, uint32_t textarget, uint32_t texture,
                                      int32_t level) {
    proto::FramebufferTexture2DRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::FramebufferTexture2D, sizeof(req), current_ctx_, 0},
        target, attachment, textarget, texture, level, 0};
    std::vector<uint8_t> resp;
    return send(&req, sizeof(req), resp) == proto::Status::Ok;
}

bool GlClient::swap_buffers(int32_t width, int32_t height, std::vector<uint8_t>& out_rgba) {
    out_rgba.clear();
    if (width <= 0 || height <= 0) return false;
    const uint64_t expected = static_cast<uint64_t>(width) * static_cast<uint64_t>(height) * 4u;
    if (expected > proto::kMaxPayloadBytes) return false;
    proto::SwapBuffersRequest req{
        {proto::kMagic, proto::kVersion, proto::Op::SwapBuffers, sizeof(req), current_ctx_, 0}, width, height};
    std::vector<uint8_t> resp;
    if (send(&req, sizeof(req), resp) != proto::Status::Ok) return false;
    if (resp.size() < sizeof(proto::ResponseHeader) + expected) return false;
    out_rgba.assign(resp.begin() + static_cast<ptrdiff_t>(sizeof(proto::ResponseHeader)),
                    resp.begin() + static_cast<ptrdiff_t>(sizeof(proto::ResponseHeader) + expected));
    return true;
}

}  // namespace pntgl
