#include "gl_dispatch.hpp"

#include <cstring>

namespace pntgl {

namespace {

void write_status_resp(proto::Status status, std::vector<uint8_t>& out) {
    proto::ResponseHeader resp{};
    resp.magic = proto::kMagic;
    resp.version = proto::kVersion;
    resp.status = status;
    resp.size = sizeof(resp);
    out.resize(sizeof(resp));
    std::memcpy(out.data(), &resp, sizeof(resp));
}

void write_handle_resp(proto::Status status, uint32_t handle, std::vector<uint8_t>& out) {
    proto::HandleResponse resp{};
    resp.hdr.magic = proto::kMagic;
    resp.hdr.version = proto::kVersion;
    resp.hdr.status = status;
    resp.hdr.size = sizeof(resp);
    resp.handle = handle;
    out.resize(sizeof(resp));
    std::memcpy(out.data(), &resp, sizeof(resp));
}

template <typename T>
T read_struct(const uint8_t* p) {
    T v{};
    std::memcpy(&v, p, sizeof(T));
    return v;
}

}  // namespace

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

proto::Status dispatch_command(const void* req, size_t req_size, GlBackend& backend,
                               std::vector<uint8_t>& out_resp) {
    const proto::Status valid = validate_command(req, req_size);
    if (valid != proto::Status::Ok) {
        write_status_resp(valid, out_resp);
        return valid;
    }

    const auto* bytes = static_cast<const uint8_t*>(req);
    const auto hdr = read_struct<proto::CommandHeader>(bytes);
    proto::Status st = proto::Status::Ok;

    switch (hdr.op) {
        case proto::Op::Ping:
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;

        case proto::Op::GetCaps: {
            proto::CapsResponse caps{};
            st = backend.get_caps(caps);
            caps.hdr.magic = proto::kMagic;
            caps.hdr.version = proto::kVersion;
            caps.hdr.status = st;
            caps.hdr.size = sizeof(caps);
            out_resp.resize(sizeof(caps));
            std::memcpy(out_resp.data(), &caps, sizeof(caps));
            return st;
        }

        case proto::Op::CreateContext: {
            const auto r = read_struct<proto::CreateContextRequest>(bytes);
            uint32_t ctx = 0;
            st = backend.create_context(r, ctx);
            write_handle_resp(st, ctx, out_resp);
            return st;
        }

        case proto::Op::DestroyContext: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            st = backend.destroy_context(r.handle);
            write_status_resp(st, out_resp);
            return st;
        }

        case proto::Op::MakeCurrent: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            st = backend.make_current(r.handle);
            write_status_resp(st, out_resp);
            return st;
        }

        case proto::Op::GetError:
            write_handle_resp(proto::Status::Ok, backend.get_error(), out_resp);
            return proto::Status::Ok;

        case proto::Op::Viewport: {
            const auto r = read_struct<proto::ViewportRequest>(bytes);
            if (r.width < 0 || r.height < 0) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            backend.viewport(r.x, r.y, r.width, r.height);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::ClearColor: {
            const auto r = read_struct<proto::ClearColorRequest>(bytes);
            backend.clear_color(r.r, r.g, r.b, r.a);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::Clear: {
            const auto r = read_struct<proto::ClearRequest>(bytes);
            backend.clear(r.mask);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::Finish:
            backend.finish();
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;

        case proto::Op::Flush:
            backend.flush();
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;

        case proto::Op::CreateShader: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            const uint32_t sh = backend.create_shader(r.arg0);
            st = sh ? proto::Status::Ok : proto::Status::OutOfMemory;
            write_handle_resp(st, sh, out_resp);
            return st;
        }

        case proto::Op::DeleteShader: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.delete_shader(r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::ShaderSource: {
            const auto r = read_struct<proto::ShaderSourceRequest>(bytes);
            const size_t avail = hdr.size - sizeof(r);
            if (r.byte_length != avail) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            const char* src = reinterpret_cast<const char*>(bytes + sizeof(r));
            st = backend.shader_source(r.shader, src, r.byte_length);
            write_status_resp(st, out_resp);
            return st;
        }

        case proto::Op::CompileShader: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            st = backend.compile_shader(r.handle);
            write_status_resp(st, out_resp);
            return st;
        }

        case proto::Op::CreateProgram: {
            const uint32_t prog = backend.create_program();
            st = prog ? proto::Status::Ok : proto::Status::OutOfMemory;
            write_handle_resp(st, prog, out_resp);
            return st;
        }

        case proto::Op::DeleteProgram: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.delete_program(r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::AttachShader: {
            const auto r = read_struct<proto::AttachShaderRequest>(bytes);
            backend.attach_shader(r.program, r.shader);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::LinkProgram: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            st = backend.link_program(r.handle);
            write_status_resp(st, out_resp);
            return st;
        }

        case proto::Op::UseProgram: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.use_program(r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::GenBuffers: {
            const uint32_t buf = backend.gen_buffer();
            st = buf ? proto::Status::Ok : proto::Status::OutOfMemory;
            write_handle_resp(st, buf, out_resp);
            return st;
        }

        case proto::Op::DeleteBuffers: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.delete_buffer(r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::BindBuffer: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.bind_buffer(r.arg0, r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::BufferData: {
            const auto r = read_struct<proto::BufferDataRequest>(bytes);
            const size_t avail = hdr.size - sizeof(r);
            if (r.byte_length != avail) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            const void* data = r.byte_length ? (bytes + sizeof(r)) : nullptr;
            st = backend.buffer_data(r.target, r.usage, data, r.byte_length);
            write_status_resp(st, out_resp);
            return st;
        }

        case proto::Op::GenVertexArrays: {
            const uint32_t vao = backend.gen_vertex_array();
            st = vao ? proto::Status::Ok : proto::Status::OutOfMemory;
            write_handle_resp(st, vao, out_resp);
            return st;
        }

        case proto::Op::DeleteVertexArrays: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.delete_vertex_array(r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::BindVertexArray: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.bind_vertex_array(r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::EnableVertexAttribArray: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.enable_vertex_attrib_array(r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::VertexAttribPointer: {
            const auto r = read_struct<proto::VertexAttribPointerRequest>(bytes);
            backend.vertex_attrib_pointer(r);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::DrawArrays: {
            const auto r = read_struct<proto::DrawArraysRequest>(bytes);
            if (r.count < 0) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            backend.draw_arrays(r.mode, r.first, r.count);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::DrawElements: {
            const auto r = read_struct<proto::DrawElementsRequest>(bytes);
            if (r.count < 0) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            backend.draw_elements(r.mode, r.count, r.type, r.offset);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::ReadPixels: {
            const auto r = read_struct<proto::ReadPixelsRequest>(bytes);
            if (r.width <= 0 || r.height <= 0) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            const uint64_t expected = static_cast<uint64_t>(r.width) * static_cast<uint64_t>(r.height) * 4u;
            if (expected > proto::kMaxPayloadBytes) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            std::vector<uint8_t> pixels;
            st = backend.read_pixels(r, pixels);
            if (st != proto::Status::Ok || pixels.size() != expected) {
                const auto err = (st == proto::Status::Ok) ? proto::Status::InvalidArg : st;
                write_status_resp(err, out_resp);
                return err;
            }
            proto::ResponseHeader resp{};
            resp.magic = proto::kMagic;
            resp.version = proto::kVersion;
            resp.status = proto::Status::Ok;
            resp.size = static_cast<uint32_t>(sizeof(resp) + pixels.size());
            out_resp.resize(resp.size);
            std::memcpy(out_resp.data(), &resp, sizeof(resp));
            std::memcpy(out_resp.data() + sizeof(resp), pixels.data(), pixels.size());
            return proto::Status::Ok;
        }

        case proto::Op::GetString: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            std::string text;
            st = backend.get_string(r.arg0, text);
            if (st != proto::Status::Ok) {
                write_status_resp(st, out_resp);
                return st;
            }
            if (text.size() > proto::kMaxPayloadBytes) {
                write_status_resp(proto::Status::OutOfMemory, out_resp);
                return proto::Status::OutOfMemory;
            }
            proto::ResponseHeader resp{};
            resp.magic = proto::kMagic;
            resp.version = proto::kVersion;
            resp.status = proto::Status::Ok;
            resp.size = static_cast<uint32_t>(sizeof(resp) + text.size());
            out_resp.resize(resp.size);
            std::memcpy(out_resp.data(), &resp, sizeof(resp));
            if (!text.empty()) std::memcpy(out_resp.data() + sizeof(resp), text.data(), text.size());
            return proto::Status::Ok;
        }

        case proto::Op::GetIntegerv: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            int32_t value = 0;
            st = backend.get_integerv(r.arg0, value);
            write_handle_resp(st, static_cast<uint32_t>(value), out_resp);
            return st;
        }

        case proto::Op::Enable: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.enable(r.arg0);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::Disable: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.disable(r.arg0);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::DepthFunc: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.depth_func(r.arg0);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::BlendFunc: {
            const auto r = read_struct<proto::BlendFuncRequest>(bytes);
            backend.blend_func(r.sfactor, r.dfactor);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::GenTextures: {
            const uint32_t tex = backend.gen_texture();
            st = tex ? proto::Status::Ok : proto::Status::OutOfMemory;
            write_handle_resp(st, tex, out_resp);
            return st;
        }

        case proto::Op::DeleteTextures: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.delete_texture(r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::BindTexture: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.bind_texture(r.arg0, r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::ActiveTexture: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.active_texture(r.arg0);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::TexParameteri: {
            const auto r = read_struct<proto::TexParameteriRequest>(bytes);
            backend.tex_parameteri(r.target, r.pname, r.param);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::TexImage2D: {
            const auto r = read_struct<proto::TexImage2DRequest>(bytes);
            const size_t avail = hdr.size - sizeof(r);
            if (r.width < 0 || r.height < 0 || r.byte_length != avail) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            const void* pixels = r.byte_length ? (bytes + sizeof(r)) : nullptr;
            st = backend.tex_image_2d(r, pixels, r.byte_length);
            write_status_resp(st, out_resp);
            return st;
        }

        case proto::Op::GetUniformLocation: {
            const auto r = read_struct<proto::NameLookupRequest>(bytes);
            const size_t avail = hdr.size - sizeof(r);
            if (r.name_length == 0 || r.name_length != avail || r.name_length > 256u) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            const std::string name(reinterpret_cast<const char*>(bytes + sizeof(r)), r.name_length);
            const int32_t loc = backend.get_uniform_location(r.program, name.c_str());
            write_handle_resp(proto::Status::Ok, static_cast<uint32_t>(loc), out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::Uniform1i: {
            const auto r = read_struct<proto::Uniform1iRequest>(bytes);
            backend.uniform1i(r.location, r.v0);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::Uniform1f: {
            const auto r = read_struct<proto::Uniform1fRequest>(bytes);
            backend.uniform1f(r.location, r.v0);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::Uniform4f: {
            const auto r = read_struct<proto::Uniform4fRequest>(bytes);
            backend.uniform4f(r.location, r.v0, r.v1, r.v2, r.v3);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::UniformMatrix4fv: {
            const auto r = read_struct<proto::UniformMatrix4fvRequest>(bytes);
            backend.uniform_matrix4fv(r.location, r.transpose != 0, r.m);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::GetUniformBlockIndex: {
            const auto r = read_struct<proto::NameLookupRequest>(bytes);
            const size_t avail = hdr.size - sizeof(r);
            if (r.name_length == 0 || r.name_length != avail || r.name_length > 256u) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            const std::string name(reinterpret_cast<const char*>(bytes + sizeof(r)), r.name_length);
            const uint32_t idx = backend.get_uniform_block_index(r.program, name.c_str());
            write_handle_resp(proto::Status::Ok, idx, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::UniformBlockBinding: {
            const auto r = read_struct<proto::UniformBlockBindingRequest>(bytes);
            backend.uniform_block_binding(r.program, r.block_index, r.binding);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::BindBufferBase: {
            const auto r = read_struct<proto::BindBufferBaseRequest>(bytes);
            backend.bind_buffer_base(r.target, r.index, r.buffer);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::GenFramebuffers: {
            const uint32_t fb = backend.gen_framebuffer();
            st = fb ? proto::Status::Ok : proto::Status::OutOfMemory;
            write_handle_resp(st, fb, out_resp);
            return st;
        }

        case proto::Op::DeleteFramebuffers: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.delete_framebuffer(r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::BindFramebuffer: {
            const auto r = read_struct<proto::HandleRequest>(bytes);
            backend.bind_framebuffer(r.arg0, r.handle);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::FramebufferTexture2D: {
            const auto r = read_struct<proto::FramebufferTexture2DRequest>(bytes);
            backend.framebuffer_texture_2d(r);
            write_status_resp(proto::Status::Ok, out_resp);
            return proto::Status::Ok;
        }

        case proto::Op::SwapBuffers: {
            const auto r = read_struct<proto::SwapBuffersRequest>(bytes);
            if (r.width <= 0 || r.height <= 0) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            const uint64_t expected = static_cast<uint64_t>(r.width) * static_cast<uint64_t>(r.height) * 4u;
            if (expected > proto::kMaxPayloadBytes) {
                write_status_resp(proto::Status::InvalidArg, out_resp);
                return proto::Status::InvalidArg;
            }
            std::vector<uint8_t> rgba;
            st = backend.swap_buffers(r.width, r.height, rgba);
            if (st != proto::Status::Ok || rgba.size() != expected) {
                const auto err = (st == proto::Status::Ok) ? proto::Status::InvalidArg : st;
                write_status_resp(err, out_resp);
                return err;
            }
            proto::ResponseHeader resp{};
            resp.magic = proto::kMagic;
            resp.version = proto::kVersion;
            resp.status = proto::Status::Ok;
            resp.size = static_cast<uint32_t>(sizeof(resp) + rgba.size());
            out_resp.resize(resp.size);
            std::memcpy(out_resp.data(), &resp, sizeof(resp));
            std::memcpy(out_resp.data() + sizeof(resp), rgba.data(), rgba.size());
            return proto::Status::Ok;
        }
    }

    write_status_resp(proto::Status::InvalidOp, out_resp);
    return proto::Status::InvalidOp;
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
    // GLES 3.0 satisfies core OpenGL 3.2 fundamentals (VAO, UBO, MRT, GLSL 300 es).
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
