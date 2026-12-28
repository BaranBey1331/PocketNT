// pntgl: Android-side OpenGL ES 3.x probe and triangle self-test daemon.
// First step toward OpenGL 3+ for Windows programs (mGBA, Teeworlds, etc.):
// verifies hardware-accelerated EGL + GLES 3.x directly on the phone's GPU
// before adding the Windows ICD / GLSL translation layer.
//
// Usage:
//   pntgl --probe      prints vendor, renderer, version, glsl, GL 3.2+ status, ok (via PTGL GetCaps)
//   pntgl --triangle   renders a 64x64 offscreen red triangle and verifies pixels
//   pntgl --gl32       runs an OpenGL 3.2+ (GLSL 150/330) VAO+VBO+UBO+texture test
//   pntgl --ipc-test   renders through dispatch_command() end-to-end on native libGLESv3
//   pntgl --serve      serves framed PTGL commands on stdin/stdout directly on the phone's GPU
#include "gl_dispatch.hpp"
#include "glsl_es.hpp"

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace {

constexpr int kSize = 64;

struct EglContext {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;

    ~EglContext() {
        if (display != EGL_NO_DISPLAY) {
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
            if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
            eglTerminate(display);
        }
    }

    bool init(int width, int height) {
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display == EGL_NO_DISPLAY) {
            std::puts("no: eglGetDisplay failed");
            return false;
        }
        EGLint major = 0, minor = 0;
        if (!eglInitialize(display, &major, &minor)) {
            std::puts("no: eglInitialize failed");
            return false;
        }
        if (!eglBindAPI(EGL_OPENGL_ES_API)) {
            std::puts("no: eglBindAPI(GLES) failed");
            return false;
        }

        const EGLint cfg_attr[] = {
            EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8,
            EGL_NONE,
        };
        EGLConfig cfg = nullptr;
        EGLint num = 0;
        if (!eglChooseConfig(display, cfg_attr, &cfg, 1, &num) || num < 1) {
            std::puts("no: no EGL OpenGL ES 3 config");
            return false;
        }

        const EGLint pbuf_attr[] = {
            EGL_WIDTH, width,
            EGL_HEIGHT, height,
            EGL_NONE,
        };
        surface = eglCreatePbufferSurface(display, cfg, pbuf_attr);
        if (surface == EGL_NO_SURFACE) {
            std::puts("no: eglCreatePbufferSurface failed");
            return false;
        }

        const EGLint ctx_attr[] = {
            EGL_CONTEXT_CLIENT_VERSION, 3,
            EGL_NONE,
        };
        context = eglCreateContext(display, cfg, EGL_NO_CONTEXT, ctx_attr);
        if (context == EGL_NO_CONTEXT) {
            std::puts("no: eglCreateContext(ES3) failed");
            return false;
        }

        if (!eglMakeCurrent(display, surface, surface, context)) {
            std::puts("no: eglMakeCurrent failed");
            return false;
        }
        return true;
    }
};

GLuint compile_shader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    if (!sh) return 0;
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = {};
        glGetShaderInfoLog(sh, sizeof(log) - 1, nullptr, log);
        std::printf("no: shader compile failed: %s\n", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

void copy_cstr(char* dst, size_t cap, const char* src) {
    if (!dst || !cap) return;
    if (!src) src = "unknown";
    std::strncpy(dst, src, cap - 1);
    dst[cap - 1] = '\0';
}

// Native Android OpenGL ES 3.x backend wired directly to libEGL/libGLESv3 (no VM/JIT).
class NativeGlesBackend final : public pntgl::GlBackend {
public:
    explicit NativeGlesBackend(EglContext& egl) : egl_(egl) {}

    pntgl::proto::Status get_caps(pntgl::proto::CapsResponse& out) override {
        const auto str = [](GLenum e) {
            const GLubyte* s = glGetString(e);
            return s ? reinterpret_cast<const char*>(s) : "unknown";
        };
        GLint major = 0, minor = 0, max_tex = 0, max_ubo = 0;
        GLint max_attribs = 0, max_draw_buffers = 0, max_combined_tex = 0, max_samples = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex);
        glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE, &max_ubo);
        glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &max_attribs);
        glGetIntegerv(GL_MAX_DRAW_BUFFERS, &max_draw_buffers);
        glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &max_combined_tex);
        glGetIntegerv(GL_MAX_SAMPLES, &max_samples);

        out.gles_major = major;
        out.gles_minor = minor;
        pntgl::map_desktop_gl_version(major, minor, max_attribs, max_draw_buffers, out.gl_major, out.gl_minor);
        out.max_texture_size = max_tex;
        out.max_ubo_size = max_ubo;
        out.max_vertex_attribs = max_attribs;
        out.max_draw_buffers = max_draw_buffers;
        out.max_combined_tex_units = max_combined_tex;
        out.max_samples = max_samples;
        out.flags = pntgl::is_gl32_capable(major, minor, max_attribs, max_draw_buffers) ? pntgl::proto::kCapGl32 : 0;
        copy_cstr(out.vendor, sizeof(out.vendor), str(GL_VENDOR));
        copy_cstr(out.renderer, sizeof(out.renderer), str(GL_RENDERER));
        copy_cstr(out.version, sizeof(out.version), str(GL_VERSION));
        copy_cstr(out.glsl, sizeof(out.glsl), str(GL_SHADING_LANGUAGE_VERSION));
        return pntgl::proto::Status::Ok;
    }

    pntgl::proto::Status create_context(const pntgl::proto::CreateContextRequest& req, uint32_t& out_ctx) override {
        GLint major = 0, minor = 0, max_attribs = 0, max_draw_buffers = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &max_attribs);
        glGetIntegerv(GL_MAX_DRAW_BUFFERS, &max_draw_buffers);
        if (req.req_major >= 3 && req.req_minor >= 2 &&
            !pntgl::is_gl32_capable(major, minor, max_attribs, max_draw_buffers)) {
            return pntgl::proto::Status::Unsupported;
        }
        (void)egl_;
        out_ctx = 1u;
        return pntgl::proto::Status::Ok;
    }

    pntgl::proto::Status destroy_context(uint32_t ctx) override {
        return ctx == 1u ? pntgl::proto::Status::Ok : pntgl::proto::Status::BadContext;
    }

    pntgl::proto::Status make_current(uint32_t ctx) override {
        return (ctx == 0u || ctx == 1u) ? pntgl::proto::Status::Ok : pntgl::proto::Status::BadContext;
    }

    uint32_t get_error() override { return static_cast<uint32_t>(glGetError()); }
    void viewport(int32_t x, int32_t y, int32_t w, int32_t h) override { glViewport(x, y, w, h); }
    void clear_color(float r, float g, float b, float a) override { glClearColor(r, g, b, a); }
    void clear(uint32_t mask) override { glClear(static_cast<GLbitfield>(mask)); }
    void finish() override { glFinish(); }
    void flush() override { glFlush(); }

    uint32_t create_shader(uint32_t shader_type) override {
        const GLuint sh = glCreateShader(static_cast<GLenum>(shader_type));
        if (sh) shader_types_[sh] = shader_type;
        return sh;
    }
    void delete_shader(uint32_t shader) override {
        shader_types_.erase(shader);
        glDeleteShader(shader);
    }
    pntgl::proto::Status shader_source(uint32_t shader, const char* src, size_t len) override {
        auto it = shader_types_.find(shader);
        if (it == shader_types_.end()) return pntgl::proto::Status::InvalidArg;
        const bool is_frag = it->second == GL_FRAGMENT_SHADER;
        const std::string translated = pntgl::translate_glsl_to_es3(std::string(src, len), is_frag);
        const char* ptr = translated.c_str();
        const GLint slen = static_cast<GLint>(translated.size());
        glShaderSource(shader, 1, &ptr, &slen);
        return pntgl::proto::Status::Ok;
    }
    pntgl::proto::Status compile_shader(uint32_t shader) override {
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        return ok ? pntgl::proto::Status::Ok : pntgl::proto::Status::CompileError;
    }

    uint32_t create_program() override { return glCreateProgram(); }
    void delete_program(uint32_t program) override { glDeleteProgram(program); }
    void attach_shader(uint32_t program, uint32_t shader) override { glAttachShader(program, shader); }
    pntgl::proto::Status link_program(uint32_t program) override {
        glLinkProgram(program);
        GLint ok = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        return ok ? pntgl::proto::Status::Ok : pntgl::proto::Status::LinkError;
    }
    void use_program(uint32_t program) override { glUseProgram(program); }

    uint32_t gen_buffer() override {
        GLuint id = 0;
        glGenBuffers(1, &id);
        return id;
    }
    void delete_buffer(uint32_t buf) override { glDeleteBuffers(1, &buf); }
    void bind_buffer(uint32_t target, uint32_t buf) override { glBindBuffer(static_cast<GLenum>(target), buf); }
    pntgl::proto::Status buffer_data(uint32_t target, uint32_t usage, const void* data, size_t len) override {
        glBufferData(static_cast<GLenum>(target), static_cast<GLsizeiptr>(len), data, static_cast<GLenum>(usage));
        return pntgl::proto::Status::Ok;
    }

    uint32_t gen_vertex_array() override {
        GLuint id = 0;
        glGenVertexArrays(1, &id);
        return id;
    }
    void delete_vertex_array(uint32_t vao) override { glDeleteVertexArrays(1, &vao); }
    void bind_vertex_array(uint32_t vao) override { glBindVertexArray(vao); }
    void enable_vertex_attrib_array(uint32_t index) override { glEnableVertexAttribArray(index); }
    void vertex_attrib_pointer(const pntgl::proto::VertexAttribPointerRequest& req) override {
        glVertexAttribPointer(req.index, req.size, static_cast<GLenum>(req.type),
                              req.normalized ? GL_TRUE : GL_FALSE, req.stride,
                              reinterpret_cast<const void*>(static_cast<uintptr_t>(req.offset)));
    }

    void draw_arrays(uint32_t mode, int32_t first, int32_t count) override {
        glDrawArrays(static_cast<GLenum>(mode), first, count);
    }
    void draw_elements(uint32_t mode, int32_t count, uint32_t type, uint32_t offset) override {
        glDrawElements(static_cast<GLenum>(mode), count, static_cast<GLenum>(type),
                       reinterpret_cast<const void*>(static_cast<uintptr_t>(offset)));
    }
    pntgl::proto::Status read_pixels(const pntgl::proto::ReadPixelsRequest& req,
                                     std::vector<uint8_t>& out_rgba) override {
        if (req.format != GL_RGBA || req.type != GL_UNSIGNED_BYTE) {
            return pntgl::proto::Status::Unsupported;
        }
        const size_t bytes = static_cast<size_t>(req.width) * static_cast<size_t>(req.height) * 4u;
        out_rgba.assign(bytes, 0);
        glReadPixels(req.x, req.y, req.width, req.height, GL_RGBA, GL_UNSIGNED_BYTE, out_rgba.data());
        return pntgl::proto::Status::Ok;
    }

    pntgl::proto::Status get_string(uint32_t name, std::string& out) override {
        if (name == GL_VERSION) {
            pntgl::proto::CapsResponse caps{};
            get_caps(caps);
            out = pntgl::format_gl_version(caps);
            return pntgl::proto::Status::Ok;
        }
        const GLubyte* s = glGetString(static_cast<GLenum>(name));
        out = s ? reinterpret_cast<const char*>(s) : "";
        return pntgl::proto::Status::Ok;
    }
    pntgl::proto::Status get_integerv(uint32_t pname, int32_t& out) override {
        GLint v = 0;
        glGetIntegerv(static_cast<GLenum>(pname), &v);
        out = v;
        return pntgl::proto::Status::Ok;
    }
    void enable(uint32_t cap) override { glEnable(static_cast<GLenum>(cap)); }
    void disable(uint32_t cap) override { glDisable(static_cast<GLenum>(cap)); }
    void depth_func(uint32_t func) override { glDepthFunc(static_cast<GLenum>(func)); }
    void blend_func(uint32_t sfactor, uint32_t dfactor) override {
        glBlendFunc(static_cast<GLenum>(sfactor), static_cast<GLenum>(dfactor));
    }

    uint32_t gen_texture() override {
        GLuint id = 0;
        glGenTextures(1, &id);
        return id;
    }
    void delete_texture(uint32_t tex) override { glDeleteTextures(1, &tex); }
    void bind_texture(uint32_t target, uint32_t tex) override { glBindTexture(static_cast<GLenum>(target), tex); }
    void active_texture(uint32_t unit) override { glActiveTexture(static_cast<GLenum>(unit)); }
    void tex_parameteri(uint32_t target, uint32_t pname, int32_t param) override {
        glTexParameteri(static_cast<GLenum>(target), static_cast<GLenum>(pname), param);
    }
    pntgl::proto::Status tex_image_2d(const pntgl::proto::TexImage2DRequest& req, const void* pixels,
                                      size_t len) override {
        (void)len;
        glTexImage2D(static_cast<GLenum>(req.target), req.level, req.internal_format, req.width, req.height, 0,
                     static_cast<GLenum>(req.format), static_cast<GLenum>(req.type), pixels);
        return pntgl::proto::Status::Ok;
    }

    int32_t get_uniform_location(uint32_t program, const char* name) override {
        return glGetUniformLocation(program, name);
    }
    void uniform1i(int32_t loc, int32_t v0) override { glUniform1i(loc, v0); }
    void uniform1f(int32_t loc, float v0) override { glUniform1f(loc, v0); }
    void uniform4f(int32_t loc, float v0, float v1, float v2, float v3) override { glUniform4f(loc, v0, v1, v2, v3); }
    void uniform_matrix4fv(int32_t loc, bool transpose, const float* value) override {
        glUniformMatrix4fv(loc, 1, transpose ? GL_TRUE : GL_FALSE, value);
    }
    uint32_t get_uniform_block_index(uint32_t program, const char* name) override {
        return glGetUniformBlockIndex(program, name);
    }
    void uniform_block_binding(uint32_t program, uint32_t block_index, uint32_t binding) override {
        glUniformBlockBinding(program, block_index, binding);
    }
    void bind_buffer_base(uint32_t target, uint32_t index, uint32_t buffer) override {
        glBindBufferBase(static_cast<GLenum>(target), index, buffer);
    }

    uint32_t gen_framebuffer() override {
        GLuint id = 0;
        glGenFramebuffers(1, &id);
        return id;
    }
    void delete_framebuffer(uint32_t fb) override { glDeleteFramebuffers(1, &fb); }
    void bind_framebuffer(uint32_t target, uint32_t fb) override {
        glBindFramebuffer(static_cast<GLenum>(target), fb);
    }
    void framebuffer_texture_2d(const pntgl::proto::FramebufferTexture2DRequest& req) override {
        glFramebufferTexture2D(static_cast<GLenum>(req.target), static_cast<GLenum>(req.attachment),
                               static_cast<GLenum>(req.textarget), req.texture, req.level);
    }
    pntgl::proto::Status swap_buffers(int32_t width, int32_t height, std::vector<uint8_t>& out_rgba) override {
        glFinish();
        const size_t bytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
        out_rgba.assign(bytes, 0);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, out_rgba.data());
        return pntgl::proto::Status::Ok;
    }

private:
    EglContext& egl_;
    std::unordered_map<uint32_t, uint32_t> shader_types_;
};

int run_probe(EglContext& egl) {
    if (!egl.init(1, 1)) return 1;
    NativeGlesBackend backend(egl);
    pntgl::proto::CommandHeader req{};
    req.magic = pntgl::proto::kMagic;
    req.version = pntgl::proto::kVersion;
    req.op = pntgl::proto::Op::GetCaps;
    req.size = sizeof(req);
    std::vector<uint8_t> resp;
    if (pntgl::dispatch_command(&req, sizeof(req), backend, resp) != pntgl::proto::Status::Ok ||
        resp.size() < sizeof(pntgl::proto::CapsResponse)) {
        std::puts("no: PTGL GetCaps failed");
        return 1;
    }
    pntgl::proto::CapsResponse caps{};
    std::memcpy(&caps, resp.data(), sizeof(caps));
    const std::string desktop_ver = pntgl::format_gl_version(caps);
    std::printf(
        "vendor %s\nrenderer %s\nversion %s\nglsl %s\ngles %d.%d\n"
        "desktop_gl %s\ngl_32_capable %s\nmax_texture %d\nmax_ubo %d\n"
        "max_vertex_attribs %d\nmax_draw_buffers %d\nmax_combined_tex_units %d\nmax_samples %d\nok\n",
        caps.vendor, caps.renderer, caps.version, caps.glsl, caps.gles_major, caps.gles_minor,
        desktop_ver.c_str(), (caps.flags & pntgl::proto::kCapGl32) ? "yes" : "no",
        caps.max_texture_size, caps.max_ubo_size, caps.max_vertex_attribs,
        caps.max_draw_buffers, caps.max_combined_tex_units, caps.max_samples);
    return 0;
}

int run_ipc_test(EglContext& egl) {
    if (!egl.init(kSize, kSize)) return 1;
    NativeGlesBackend backend(egl);
    std::vector<uint8_t> resp;

    auto send = [&](const void* pkt, size_t len) -> pntgl::proto::Status {
        return pntgl::dispatch_command(pkt, len, backend, resp);
    };
    auto handle_of = [&]() -> uint32_t {
        pntgl::proto::HandleResponse hr{};
        if (resp.size() < sizeof(hr)) return 0;
        std::memcpy(&hr, resp.data(), sizeof(hr));
        return hr.handle;
    };

    pntgl::proto::CreateContextRequest cc{};
    cc.hdr = {pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::CreateContext, sizeof(cc), 0, 0};
    cc.req_major = 3;
    cc.req_minor = 2;
    cc.profile_mask = static_cast<uint32_t>(pntgl::proto::ProfileMask::Core);
    if (send(&cc, sizeof(cc)) != pntgl::proto::Status::Ok) {
        std::puts("no: CreateContext(3.2) failed");
        return 1;
    }

    auto make_shader = [&](uint32_t type, const char* src) -> uint32_t {
        pntgl::proto::HandleRequest cr{};
        cr.hdr = {pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::CreateShader, sizeof(cr), 1, 0};
        cr.arg0 = type;
        if (send(&cr, sizeof(cr)) != pntgl::proto::Status::Ok) return 0;
        const uint32_t sh = handle_of();
        const size_t slen = std::strlen(src);
        std::vector<uint8_t> spkt(sizeof(pntgl::proto::ShaderSourceRequest) + slen);
        pntgl::proto::ShaderSourceRequest sr{};
        sr.hdr = {pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::ShaderSource,
                  static_cast<uint32_t>(spkt.size()), 1, 0};
        sr.shader = sh;
        sr.byte_length = static_cast<uint32_t>(slen);
        std::memcpy(spkt.data(), &sr, sizeof(sr));
        std::memcpy(spkt.data() + sizeof(sr), src, slen);
        if (send(spkt.data(), spkt.size()) != pntgl::proto::Status::Ok) return 0;
        pntgl::proto::HandleRequest comp{};
        comp.hdr = {pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::CompileShader, sizeof(comp), 1, 0};
        comp.handle = sh;
        return send(&comp, sizeof(comp)) == pntgl::proto::Status::Ok ? sh : 0;
    };

    const uint32_t vs = make_shader(
        GL_VERTEX_SHADER,
        "#version 330 core\n"
        "void main() {\n"
        "    vec2 p = vec2(0.0, 0.6);\n"
        "    if (gl_VertexID == 0) p = vec2(-0.6, -0.6);\n"
        "    else if (gl_VertexID == 1) p = vec2(0.6, -0.6);\n"
        "    gl_Position = vec4(p, 0.0, 1.0);\n"
        "}\n");
    const uint32_t fs = vs ? make_shader(
        GL_FRAGMENT_SHADER,
        "#version 330 core\n"
        "out vec4 outColor;\n"
        "void main() { outColor = vec4(1.0, 0.0, 0.0, 1.0); }\n") : 0;
    if (!vs || !fs) {
        std::puts("no: ipc shader compile failed");
        return 1;
    }

    pntgl::proto::CommandHeader cp{pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::CreateProgram, sizeof(pntgl::proto::CommandHeader), 1, 0};
    if (send(&cp, sizeof(cp)) != pntgl::proto::Status::Ok) return 1;
    const uint32_t prog = handle_of();
    for (uint32_t sh : {vs, fs}) {
        pntgl::proto::AttachShaderRequest ar{};
        ar.hdr = {pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::AttachShader, sizeof(ar), 1, 0};
        ar.program = prog;
        ar.shader = sh;
        send(&ar, sizeof(ar));
    }
    pntgl::proto::HandleRequest lr{{pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::LinkProgram, sizeof(pntgl::proto::HandleRequest), 1, 0}, prog, 0};
    if (send(&lr, sizeof(lr)) != pntgl::proto::Status::Ok) {
        std::puts("no: ipc program link failed");
        return 1;
    }
    pntgl::proto::CommandHeader gvao{pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::GenVertexArrays, sizeof(pntgl::proto::CommandHeader), 1, 0};
    send(&gvao, sizeof(gvao));
    const uint32_t vao = handle_of();
    pntgl::proto::HandleRequest bvao{{pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::BindVertexArray, sizeof(pntgl::proto::HandleRequest), 1, 0}, vao, 0};
    send(&bvao, sizeof(bvao));
    pntgl::proto::ViewportRequest vp{{pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::Viewport, sizeof(pntgl::proto::ViewportRequest), 1, 0}, 0, 0, kSize, kSize};
    send(&vp, sizeof(vp));
    pntgl::proto::ClearColorRequest clr{{pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::ClearColor, sizeof(pntgl::proto::ClearColorRequest), 1, 0}, 0.0f, 0.0f, 0.0f, 1.0f};
    send(&clr, sizeof(clr));
    pntgl::proto::ClearRequest cm{{pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::Clear, sizeof(pntgl::proto::ClearRequest), 1, 0}, GL_COLOR_BUFFER_BIT, 0};
    send(&cm, sizeof(cm));
    pntgl::proto::HandleRequest up{{pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::UseProgram, sizeof(pntgl::proto::HandleRequest), 1, 0}, prog, 0};
    send(&up, sizeof(up));
    pntgl::proto::DrawArraysRequest da{{pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::DrawArrays, sizeof(pntgl::proto::DrawArraysRequest), 1, 0}, GL_TRIANGLES, 0, 3, 0};
    send(&da, sizeof(da));
    pntgl::proto::CommandHeader fin{pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::Finish, sizeof(pntgl::proto::CommandHeader), 1, 0};
    send(&fin, sizeof(fin));
    pntgl::proto::ReadPixelsRequest rp{{pntgl::proto::kMagic, pntgl::proto::kVersion, pntgl::proto::Op::ReadPixels, sizeof(pntgl::proto::ReadPixelsRequest), 1, 0}, 0, 0, kSize, kSize, GL_RGBA, GL_UNSIGNED_BYTE};
    if (send(&rp, sizeof(rp)) != pntgl::proto::Status::Ok) {
        std::puts("no: ipc ReadPixels failed");
        return 1;
    }

    const size_t base = sizeof(pntgl::proto::ResponseHeader);
    const size_t center_off = base + (static_cast<size_t>(kSize / 2) * kSize + (kSize / 2)) * 4;
    const uint8_t cr = resp[center_off], cg = resp[center_off + 1], cb = resp[center_off + 2];
    const uint8_t br = resp[base], bg = resp[base + 1], bb = resp[base + 2];
    std::printf("center %u,%u,%u\ncorner %u,%u,%u\n", cr, cg, cb, br, bg, bb);
    if (cr > 200 && cg < 50 && cb < 50 && br < 50 && bg < 50 && bb < 50) {
        std::puts("ipc ok");
        return 0;
    }
    std::puts("no: unexpected ipc pixels");
    return 1;
}

int run_serve(EglContext& egl) {
    if (!egl.init(kSize, kSize)) return 1;
    NativeGlesBackend backend(egl);
    std::vector<uint8_t> req_buf;
    std::vector<uint8_t> resp_buf;
    while (true) {
        pntgl::proto::CommandHeader hdr{};
        if (std::fread(&hdr, 1, sizeof(hdr), stdin) != sizeof(hdr)) break;
        if (hdr.size < sizeof(hdr) || hdr.size - sizeof(hdr) > pntgl::proto::kMaxPayloadBytes) break;
        req_buf.resize(hdr.size);
        std::memcpy(req_buf.data(), &hdr, sizeof(hdr));
        const size_t tail = hdr.size - sizeof(hdr);
        if (tail && std::fread(req_buf.data() + sizeof(hdr), 1, tail, stdin) != tail) break;
        pntgl::dispatch_command(req_buf.data(), req_buf.size(), backend, resp_buf);
        if (std::fwrite(resp_buf.data(), 1, resp_buf.size(), stdout) != resp_buf.size()) break;
        std::fflush(stdout);
    }
    return 0;
}

int run_triangle(EglContext& egl) {
    if (!egl.init(kSize, kSize)) return 1;
    const GLubyte* renderer = glGetString(GL_RENDERER);
    std::printf("gpu %s\n", renderer ? reinterpret_cast<const char*>(renderer) : "unknown");

    // Author as desktop OpenGL 3.3 Core and translate to GLSL ES 3.00 to test the full path.
    static const char* kVertSrc =
        "#version 330 core\n"
        "void main() {\n"
        "    vec2 p = vec2(0.0, 0.6);\n"
        "    if (gl_VertexID == 0) p = vec2(-0.6, -0.6);\n"
        "    else if (gl_VertexID == 1) p = vec2(0.6, -0.6);\n"
        "    gl_Position = vec4(p, 0.0, 1.0);\n"
        "}\n";
    static const char* kFragSrc =
        "#version 330 core\n"
        "out vec4 outColor;\n"
        "void main() {\n"
        "    outColor = vec4(1.0, 0.0, 0.0, 1.0);\n"
        "}\n";

    const std::string vs_es = pntgl::translate_glsl_to_es3(kVertSrc, false);
    const std::string fs_es = pntgl::translate_glsl_to_es3(kFragSrc, true);
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_es.c_str());
    GLuint fs = vs ? compile_shader(GL_FRAGMENT_SHADER, fs_es.c_str()) : 0;
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 1;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint linked = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[512] = {};
        glGetProgramInfoLog(prog, sizeof(log) - 1, nullptr, log);
        std::printf("no: program link failed: %s\n", log);
        glDeleteProgram(prog);
        return 1;
    }

    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);

    glViewport(0, 0, kSize, kSize);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glFinish();

    std::vector<uint8_t> pixels(static_cast<size_t>(kSize) * kSize * 4, 0);
    glReadPixels(0, 0, kSize, kSize, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);

    const GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        std::printf("no: GL error 0x%x\n", static_cast<unsigned>(err));
        return 1;
    }

    const size_t center_off = (static_cast<size_t>(kSize / 2) * kSize + (kSize / 2)) * 4;
    const uint8_t cr = pixels[center_off], cg = pixels[center_off + 1], cb = pixels[center_off + 2];
    const uint8_t br = pixels[0], bg = pixels[1], bb = pixels[2];
    std::printf("center %u,%u,%u\ncorner %u,%u,%u\n", cr, cg, cb, br, bg, bb);

    const bool center_red = cr > 200 && cg < 50 && cb < 50;
    const bool corner_black = br < 50 && bg < 50 && bb < 50;
    if (center_red && corner_black) {
        std::puts("triangle ok");
        return 0;
    }
    std::puts("no: unexpected triangle pixels");
    return 1;
}

int run_gl32_test(EglContext& egl) {
    if (!egl.init(kSize, kSize)) return 1;
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    const int target_es = (major > 3 || (major == 3 && minor >= 1)) ? 310 : 300;
    std::printf("gl32 target es %d (device gles %d.%d)\n", target_es, major, minor);

    // Desktop GLSL 1.50 (OpenGL 3.2 Core) vertex + fragment shaders with VBO, UBO (std140),
    // and texture sampling.
    static const char* kVertSrc =
        "#version 150 core\n"
        "in vec2 aPos;\n"
        "in vec2 aUv;\n"
        "out vec2 vUv;\n"
        "layout(std140) uniform Transform {\n"
        "    vec2 uScale;\n"
        "};\n"
        "void main() {\n"
        "    vUv = aUv;\n"
        "    gl_Position = vec4(aPos * uScale, 0.0, 1.0);\n"
        "}\n";
    static const char* kFragSrc =
        "#version 150 core\n"
        "in vec2 vUv;\n"
        "uniform sampler2D uTex;\n"
        "out vec4 outColor;\n"
        "void main() {\n"
        "    outColor = texture(uTex, vUv);\n"
        "}\n";

    const std::string vs_es = pntgl::translate_glsl_to_es(kVertSrc, false, target_es);
    const std::string fs_es = pntgl::translate_glsl_to_es(kFragSrc, true, target_es);
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_es.c_str());
    GLuint fs = vs ? compile_shader(GL_FRAGMENT_SHADER, fs_es.c_str()) : 0;
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 1;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "aPos");
    glBindAttribLocation(prog, 1, "aUv");
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint linked = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[512] = {};
        glGetProgramInfoLog(prog, sizeof(log) - 1, nullptr, log);
        std::printf("no: gl32 program link failed: %s\n", log);
        glDeleteProgram(prog);
        return 1;
    }

    // Bind UBO Transform to binding point 0.
    const GLuint block_idx = glGetUniformBlockIndex(prog, "Transform");
    if (block_idx != GL_INVALID_INDEX) {
        glUniformBlockBinding(prog, block_idx, 0);
    }

    const float ubo_data[4] = {1.0f, 1.0f, 0.0f, 0.0f};
    GLuint ubo = 0;
    glGenBuffers(1, &ubo);
    glBindBuffer(GL_UNIFORM_BUFFER, ubo);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(ubo_data), ubo_data, GL_STATIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, ubo);

    // 1x1 green RGBA texture.
    const uint8_t texel[4] = {0, 255, 0, 255};
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, texel);

    const float verts[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 1.0f,
    };
    GLuint vao = 0, vbo = 0;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<const void*>(2 * sizeof(float)));

    glViewport(0, 0, kSize, kSize);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "uTex"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glFinish();

    std::vector<uint8_t> pixels(static_cast<size_t>(kSize) * kSize * 4, 0);
    glReadPixels(0, 0, kSize, kSize, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

    glBindVertexArray(0);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ubo);
    glDeleteTextures(1, &tex);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(prog);

    const GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        std::printf("no: GL error 0x%x\n", static_cast<unsigned>(err));
        return 1;
    }

    const size_t center_off = (static_cast<size_t>(kSize / 2) * kSize + (kSize / 2)) * 4;
    const uint8_t r = pixels[center_off], g = pixels[center_off + 1], b = pixels[center_off + 2];
    std::printf("center %u,%u,%u\n", r, g, b);
    if (r < 50 && g > 200 && b < 50) {
        std::puts("gl32 ok");
        return 0;
    }
    std::puts("no: unexpected gl32 pixels");
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    EglContext egl;
    if (argc > 1 && std::strcmp(argv[1], "--triangle") == 0) {
        return run_triangle(egl);
    }
    if (argc > 1 && std::strcmp(argv[1], "--gl32") == 0) {
        return run_gl32_test(egl);
    }
    if (argc > 1 && std::strcmp(argv[1], "--ipc-test") == 0) {
        return run_ipc_test(egl);
    }
    if (argc > 1 && std::strcmp(argv[1], "--serve") == 0) {
        return run_serve(egl);
    }
    return run_probe(egl);
}
