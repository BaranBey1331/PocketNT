// Windows-side pntgl.dll: forwards WGL / OpenGL 3.2+ calls over the PTGL pipe transport
// to Android's native libEGL/libGLESv3 daemon (`pntgl --serve`).
// Never spoofs OpenGL 3.2+ when the daemon is unavailable or the GPU lacks ES 3.0+.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "gl_client.hpp"
#include "gl_dispatch.hpp"

namespace {

constexpr const char* kPipeName = "\\\\.\\pipe\\pntgl";

std::mutex g_mu;
HANDLE g_pipe = INVALID_HANDLE_VALUE;
pntgl::GlClient* g_client = nullptr;
pntgl::proto::CapsResponse g_caps{};
bool g_have_caps = false;
HDC g_current_dc = nullptr;
std::string g_last_str;

bool write_all(HANDLE h, const void* buf, size_t n) {
    const auto* p = static_cast<const uint8_t*>(buf);
    while (n > 0) {
        DWORD wrote = 0;
        const DWORD chunk = n > 65536u ? 65536u : static_cast<DWORD>(n);
        if (!WriteFile(h, p, chunk, &wrote, nullptr) || wrote == 0) return false;
        p += wrote;
        n -= wrote;
    }
    return true;
}

bool read_all(HANDLE h, void* buf, size_t n) {
    auto* p = static_cast<uint8_t*>(buf);
    while (n > 0) {
        DWORD got = 0;
        const DWORD chunk = n > 65536u ? 65536u : static_cast<DWORD>(n);
        if (!ReadFile(h, p, chunk, &got, nullptr) || got == 0) return false;
        p += got;
        n -= got;
    }
    return true;
}

bool pipe_transport(const void* req, size_t req_size, std::vector<uint8_t>& resp) {
    if (g_pipe == INVALID_HANDLE_VALUE) return false;
    if (!write_all(g_pipe, req, req_size)) return false;
    pntgl::proto::ResponseHeader hdr{};
    if (!read_all(g_pipe, &hdr, sizeof(hdr))) return false;
    if (hdr.size < sizeof(hdr) || hdr.size - sizeof(hdr) > pntgl::proto::kMaxPayloadBytes) return false;
    resp.resize(hdr.size);
    std::memcpy(resp.data(), &hdr, sizeof(hdr));
    const size_t tail = hdr.size - sizeof(hdr);
    return !tail || read_all(g_pipe, resp.data() + sizeof(hdr), tail);
}

pntgl::GlClient* ensure_client() {
    if (g_client) return g_client;
    g_pipe = CreateFileA(kPipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (g_pipe == INVALID_HANDLE_VALUE) return nullptr;
    g_client = new pntgl::GlClient(pipe_transport);
    if (!g_client->get_caps(g_caps)) {
        delete g_client;
        g_client = nullptr;
        CloseHandle(g_pipe);
        g_pipe = INVALID_HANDLE_VALUE;
        return nullptr;
    }
    g_have_caps = true;
    return g_client;
}

constexpr int kWglMajorVersionArb = 0x2091;
constexpr int kWglMinorVersionArb = 0x2092;
constexpr int kWglProfileMaskArb = 0x9126;

void WINAPI pnt_glViewport(int x, int y, int w, int h) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->viewport(x, y, w, h);
}
void WINAPI pnt_glClearColor(float r, float g, float b, float a) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->clear_color(r, g, b, a);
}
void WINAPI pnt_glClear(unsigned mask) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->clear(mask);
}
void WINAPI pnt_glFinish() {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->finish();
}
void WINAPI pnt_glFlush() {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->flush();
}
unsigned WINAPI pnt_glGetError() {
    std::lock_guard lk(g_mu);
    auto* c = ensure_client();
    return c ? c->get_error() : 0x0502u;
}
unsigned WINAPI pnt_glCreateShader(unsigned type) {
    std::lock_guard lk(g_mu);
    auto* c = ensure_client();
    return c ? c->create_shader(type) : 0u;
}
void WINAPI pnt_glDeleteShader(unsigned sh) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->delete_shader(sh);
}
void WINAPI pnt_glShaderSource(unsigned sh, int count, const char* const* strings, const int* lengths) {
    if (!strings || count <= 0) return;
    std::string combined;
    for (int i = 0; i < count; ++i) {
        if (!strings[i]) continue;
        if (lengths && lengths[i] >= 0) combined.append(strings[i], static_cast<size_t>(lengths[i]));
        else combined.append(strings[i]);
    }
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->shader_source(sh, combined.data(), combined.size());
}
void WINAPI pnt_glCompileShader(unsigned sh) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->compile_shader(sh);
}
unsigned WINAPI pnt_glCreateProgram() {
    std::lock_guard lk(g_mu);
    auto* c = ensure_client();
    return c ? c->create_program() : 0u;
}
void WINAPI pnt_glDeleteProgram(unsigned prog) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->delete_program(prog);
}
void WINAPI pnt_glAttachShader(unsigned prog, unsigned sh) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->attach_shader(prog, sh);
}
void WINAPI pnt_glLinkProgram(unsigned prog) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->link_program(prog);
}
void WINAPI pnt_glUseProgram(unsigned prog) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->use_program(prog);
}
void WINAPI pnt_glDrawArrays(unsigned mode, int first, int count) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->draw_arrays(mode, first, count);
}
void WINAPI pnt_glBindVertexArray(unsigned vao) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->bind_vertex_array(vao);
}
const unsigned char* WINAPI pnt_glGetString(unsigned name) {
    std::lock_guard lk(g_mu);
    auto* c = ensure_client();
    if (!c || !c->get_string(name, g_last_str)) return nullptr;
    return reinterpret_cast<const unsigned char*>(g_last_str.c_str());
}
void WINAPI pnt_glGetIntegerv(unsigned pname, int* params) {
    if (!params) return;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->get_integerv(pname, *params);
}
void WINAPI pnt_glEnable(unsigned cap) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->enable(cap);
}
void WINAPI pnt_glDisable(unsigned cap) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->disable(cap);
}
void WINAPI pnt_glDepthFunc(unsigned func) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->depth_func(func);
}
void WINAPI pnt_glBlendFunc(unsigned sfactor, unsigned dfactor) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->blend_func(sfactor, dfactor);
}
void WINAPI pnt_glGenTextures(int n, unsigned* textures) {
    if (!textures || n <= 0) return;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) {
        for (int i = 0; i < n; ++i) textures[i] = c->gen_texture();
    }
}
void WINAPI pnt_glDeleteTextures(int n, const unsigned* textures) {
    if (!textures || n <= 0) return;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) {
        for (int i = 0; i < n; ++i) c->delete_texture(textures[i]);
    }
}
void WINAPI pnt_glBindTexture(unsigned target, unsigned tex) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->bind_texture(target, tex);
}
void WINAPI pnt_glActiveTexture(unsigned unit) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->active_texture(unit);
}
void WINAPI pnt_glTexParameteri(unsigned target, unsigned pname, int param) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->tex_parameteri(target, pname, param);
}
void WINAPI pnt_glTexImage2D(unsigned target, int level, int internal_format, int width, int height, int border,
                              unsigned format, unsigned type, const void* pixels) {
    (void)border;
    if (width < 0 || height < 0) return;
    const size_t bytes = pixels ? (static_cast<size_t>(width) * static_cast<size_t>(height) * 4u) : 0u;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->tex_image_2d(target, level, internal_format, width, height, format, type, pixels, bytes);
}
int WINAPI pnt_glGetUniformLocation(unsigned prog, const char* name) {
    std::lock_guard lk(g_mu);
    auto* c = ensure_client();
    return c ? c->get_uniform_location(prog, name) : -1;
}
void WINAPI pnt_glUniform1i(int loc, int v0) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->uniform1i(loc, v0);
}
void WINAPI pnt_glUniform1f(int loc, float v0) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->uniform1f(loc, v0);
}
void WINAPI pnt_glUniform4f(int loc, float v0, float v1, float v2, float v3) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->uniform4f(loc, v0, v1, v2, v3);
}
void WINAPI pnt_glUniformMatrix4fv(int loc, int count, unsigned char transpose, const float* value) {
    if (count < 1 || !value) return;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->uniform_matrix4fv(loc, transpose != 0, value);
}
unsigned WINAPI pnt_glGetUniformBlockIndex(unsigned prog, const char* name) {
    std::lock_guard lk(g_mu);
    auto* c = ensure_client();
    return c ? c->get_uniform_block_index(prog, name) : 0xFFFFFFFFu;
}
void WINAPI pnt_glUniformBlockBinding(unsigned prog, unsigned block_index, unsigned binding) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->uniform_block_binding(prog, block_index, binding);
}
void WINAPI pnt_glBindBufferBase(unsigned target, unsigned index, unsigned buffer) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->bind_buffer_base(target, index, buffer);
}
void WINAPI pnt_glGenFramebuffers(int n, unsigned* fbs) {
    if (!fbs || n <= 0) return;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) {
        for (int i = 0; i < n; ++i) fbs[i] = c->gen_framebuffer();
    }
}
void WINAPI pnt_glDeleteFramebuffers(int n, const unsigned* fbs) {
    if (!fbs || n <= 0) return;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) {
        for (int i = 0; i < n; ++i) c->delete_framebuffer(fbs[i]);
    }
}
void WINAPI pnt_glBindFramebuffer(unsigned target, unsigned fb) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->bind_framebuffer(target, fb);
}
void WINAPI pnt_glFramebufferTexture2D(unsigned target, unsigned attachment, unsigned textarget, unsigned tex, int level) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->framebuffer_texture_2d(target, attachment, textarget, tex, level);
}
void WINAPI pnt_glGenBuffers(int n, unsigned* bufs) {
    if (!bufs || n <= 0) return;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) {
        for (int i = 0; i < n; ++i) bufs[i] = c->gen_buffer();
    }
}
void WINAPI pnt_glDeleteBuffers(int n, const unsigned* bufs) {
    if (!bufs || n <= 0) return;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) {
        for (int i = 0; i < n; ++i) c->delete_buffer(bufs[i]);
    }
}
void WINAPI pnt_glBindBuffer(unsigned target, unsigned buf) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->bind_buffer(target, buf);
}
void WINAPI pnt_glBufferData(unsigned target, ptrdiff_t size, const void* data, unsigned usage) {
    if (size < 0) return;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->buffer_data(target, usage, data, static_cast<size_t>(size));
}
void WINAPI pnt_glGenVertexArrays(int n, unsigned* vaos) {
    if (!vaos || n <= 0) return;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) {
        for (int i = 0; i < n; ++i) vaos[i] = c->gen_vertex_array();
    }
}
void WINAPI pnt_glDeleteVertexArrays(int n, const unsigned* vaos) {
    if (!vaos || n <= 0) return;
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) {
        for (int i = 0; i < n; ++i) c->delete_vertex_array(vaos[i]);
    }
}
void WINAPI pnt_glEnableVertexAttribArray(unsigned index) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) c->enable_vertex_attrib_array(index);
}
void WINAPI pnt_glVertexAttribPointer(unsigned index, int size, unsigned type, unsigned char normalized, int stride,
                                      const void* pointer) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) {
        c->vertex_attrib_pointer(index, size, type, normalized ? 1u : 0u, stride,
                                 static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pointer)));
    }
}
void WINAPI pnt_glDrawElements(unsigned mode, int count, unsigned type, const void* indices) {
    std::lock_guard lk(g_mu);
    if (auto* c = ensure_client()) {
        c->draw_elements(mode, count, type, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(indices)));
    }
}

}  // namespace

extern "C" {

BOOL WINAPI pntglConnect() {
    std::lock_guard lk(g_mu);
    return ensure_client() != nullptr ? TRUE : FALSE;
}

void WINAPI pntglDisconnect() {
    std::lock_guard lk(g_mu);
    delete g_client;
    g_client = nullptr;
    g_have_caps = false;
    if (g_pipe != INVALID_HANDLE_VALUE) {
        CloseHandle(g_pipe);
        g_pipe = INVALID_HANDLE_VALUE;
    }
}

BOOL WINAPI pntglGetCaps(pntgl::proto::CapsResponse* out) {
    if (!out) return FALSE;
    std::lock_guard lk(g_mu);
    if (!ensure_client()) return FALSE;
    *out = g_caps;
    return TRUE;
}

BOOL WINAPI pntglIsGl32Available() {
    std::lock_guard lk(g_mu);
    return (ensure_client() && (g_caps.flags & pntgl::proto::kCapGl32)) ? TRUE : FALSE;
}

const char* WINAPI wglGetExtensionsStringARB(HDC) {
    std::lock_guard lk(g_mu);
    if (!ensure_client() || !(g_caps.flags & pntgl::proto::kCapGl32)) return "";
    return pntgl::wgl_extensions_string();
}

HGLRC WINAPI wglCreateContextAttribsARB(HDC, HGLRC, const int* attrib_list) {
    int major = 3, minor = 2, profile = static_cast<int>(pntgl::proto::ProfileMask::Core);
    if (attrib_list) {
        for (int i = 0; attrib_list[i] != 0; i += 2) {
            if (attrib_list[i] == kWglMajorVersionArb) major = attrib_list[i + 1];
            else if (attrib_list[i] == kWglMinorVersionArb) minor = attrib_list[i + 1];
            else if (attrib_list[i] == kWglProfileMaskArb) profile = attrib_list[i + 1];
        }
    }
    std::lock_guard lk(g_mu);
    auto* c = ensure_client();
    if (!c) return nullptr;
    uint32_t ctx = 0;
    if (!c->create_context(major, minor, static_cast<uint32_t>(profile), 64, 64, ctx)) return nullptr;
    return reinterpret_cast<HGLRC>(static_cast<uintptr_t>(ctx));
}

HGLRC WINAPI wglCreateContext(HDC hdc) {
    return wglCreateContextAttribsARB(hdc, nullptr, nullptr);
}

HGLRC WINAPI wglGetCurrentContext() {
    std::lock_guard lk(g_mu);
    return g_client ? reinterpret_cast<HGLRC>(static_cast<uintptr_t>(g_client->current_context())) : nullptr;
}

HDC WINAPI wglGetCurrentDC() {
    std::lock_guard lk(g_mu);
    return g_current_dc;
}

BOOL WINAPI wglMakeCurrent(HDC hdc, HGLRC hglrc) {
    std::lock_guard lk(g_mu);
    auto* c = ensure_client();
    if (!c) return FALSE;
    const uint32_t ctx = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hglrc));
    if (!c->make_current(ctx)) return FALSE;
    g_current_dc = ctx ? hdc : nullptr;
    return TRUE;
}

BOOL WINAPI SwapBuffers(HDC hdc) {
    std::lock_guard lk(g_mu);
    auto* c = ensure_client();
    if (!c || !hdc) return FALSE;
    constexpr int32_t kW = 64;
    constexpr int32_t kH = 64;
    std::vector<uint8_t> rgba;
    if (!c->swap_buffers(kW, kH, rgba)) return FALSE;
    // Swap R/B for Windows 32-bit DIB (BGRA) and blit into the target HWND DC.
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
        std::swap(rgba[i], rgba[i + 2]);
    }
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = kW;
    bmi.bmiHeader.biHeight = kH;  // bottom-up matches OpenGL origin
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    RECT rc{};
    const HWND hwnd = WindowFromDC(hdc);
    const int dw = (hwnd && GetClientRect(hwnd, &rc)) ? (rc.right - rc.left) : kW;
    const int dh = (hwnd && GetClientRect(hwnd, &rc)) ? (rc.bottom - rc.top) : kH;
    StretchDIBits(hdc, 0, 0, dw, dh, 0, 0, kW, kH, rgba.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
    return TRUE;
}

BOOL WINAPI wglDeleteContext(HGLRC hglrc) {
    std::lock_guard lk(g_mu);
    auto* c = ensure_client();
    if (!c) return FALSE;
    const uint32_t ctx = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hglrc));
    return c->destroy_context(ctx) ? TRUE : FALSE;
}

PROC WINAPI wglGetProcAddress(LPCSTR name) {
    if (!name) return nullptr;
    if (std::strcmp(name, "wglGetExtensionsStringARB") == 0) return reinterpret_cast<PROC>(&wglGetExtensionsStringARB);
    if (std::strcmp(name, "wglCreateContextAttribsARB") == 0) return reinterpret_cast<PROC>(&wglCreateContextAttribsARB);
    if (std::strcmp(name, "glViewport") == 0) return reinterpret_cast<PROC>(&pnt_glViewport);
    if (std::strcmp(name, "glClearColor") == 0) return reinterpret_cast<PROC>(&pnt_glClearColor);
    if (std::strcmp(name, "glClear") == 0) return reinterpret_cast<PROC>(&pnt_glClear);
    if (std::strcmp(name, "glFinish") == 0) return reinterpret_cast<PROC>(&pnt_glFinish);
    if (std::strcmp(name, "glFlush") == 0) return reinterpret_cast<PROC>(&pnt_glFlush);
    if (std::strcmp(name, "glGetError") == 0) return reinterpret_cast<PROC>(&pnt_glGetError);
    if (std::strcmp(name, "glCreateShader") == 0) return reinterpret_cast<PROC>(&pnt_glCreateShader);
    if (std::strcmp(name, "glDeleteShader") == 0) return reinterpret_cast<PROC>(&pnt_glDeleteShader);
    if (std::strcmp(name, "glShaderSource") == 0) return reinterpret_cast<PROC>(&pnt_glShaderSource);
    if (std::strcmp(name, "glCompileShader") == 0) return reinterpret_cast<PROC>(&pnt_glCompileShader);
    if (std::strcmp(name, "glCreateProgram") == 0) return reinterpret_cast<PROC>(&pnt_glCreateProgram);
    if (std::strcmp(name, "glDeleteProgram") == 0) return reinterpret_cast<PROC>(&pnt_glDeleteProgram);
    if (std::strcmp(name, "glAttachShader") == 0) return reinterpret_cast<PROC>(&pnt_glAttachShader);
    if (std::strcmp(name, "glLinkProgram") == 0) return reinterpret_cast<PROC>(&pnt_glLinkProgram);
    if (std::strcmp(name, "glUseProgram") == 0) return reinterpret_cast<PROC>(&pnt_glUseProgram);
    if (std::strcmp(name, "glDrawArrays") == 0) return reinterpret_cast<PROC>(&pnt_glDrawArrays);
    if (std::strcmp(name, "glDrawElements") == 0) return reinterpret_cast<PROC>(&pnt_glDrawElements);
    if (std::strcmp(name, "glBindVertexArray") == 0) return reinterpret_cast<PROC>(&pnt_glBindVertexArray);
    if (std::strcmp(name, "glGenVertexArrays") == 0) return reinterpret_cast<PROC>(&pnt_glGenVertexArrays);
    if (std::strcmp(name, "glDeleteVertexArrays") == 0) return reinterpret_cast<PROC>(&pnt_glDeleteVertexArrays);
    if (std::strcmp(name, "glEnableVertexAttribArray") == 0) return reinterpret_cast<PROC>(&pnt_glEnableVertexAttribArray);
    if (std::strcmp(name, "glVertexAttribPointer") == 0) return reinterpret_cast<PROC>(&pnt_glVertexAttribPointer);
    if (std::strcmp(name, "glGenBuffers") == 0) return reinterpret_cast<PROC>(&pnt_glGenBuffers);
    if (std::strcmp(name, "glDeleteBuffers") == 0) return reinterpret_cast<PROC>(&pnt_glDeleteBuffers);
    if (std::strcmp(name, "glBindBuffer") == 0) return reinterpret_cast<PROC>(&pnt_glBindBuffer);
    if (std::strcmp(name, "glBufferData") == 0) return reinterpret_cast<PROC>(&pnt_glBufferData);
    if (std::strcmp(name, "glGetString") == 0) return reinterpret_cast<PROC>(&pnt_glGetString);
    if (std::strcmp(name, "glGetIntegerv") == 0) return reinterpret_cast<PROC>(&pnt_glGetIntegerv);
    if (std::strcmp(name, "glEnable") == 0) return reinterpret_cast<PROC>(&pnt_glEnable);
    if (std::strcmp(name, "glDisable") == 0) return reinterpret_cast<PROC>(&pnt_glDisable);
    if (std::strcmp(name, "glDepthFunc") == 0) return reinterpret_cast<PROC>(&pnt_glDepthFunc);
    if (std::strcmp(name, "glBlendFunc") == 0) return reinterpret_cast<PROC>(&pnt_glBlendFunc);
    if (std::strcmp(name, "glGenTextures") == 0) return reinterpret_cast<PROC>(&pnt_glGenTextures);
    if (std::strcmp(name, "glDeleteTextures") == 0) return reinterpret_cast<PROC>(&pnt_glDeleteTextures);
    if (std::strcmp(name, "glBindTexture") == 0) return reinterpret_cast<PROC>(&pnt_glBindTexture);
    if (std::strcmp(name, "glActiveTexture") == 0) return reinterpret_cast<PROC>(&pnt_glActiveTexture);
    if (std::strcmp(name, "glTexParameteri") == 0) return reinterpret_cast<PROC>(&pnt_glTexParameteri);
    if (std::strcmp(name, "glTexImage2D") == 0) return reinterpret_cast<PROC>(&pnt_glTexImage2D);
    if (std::strcmp(name, "glGetUniformLocation") == 0) return reinterpret_cast<PROC>(&pnt_glGetUniformLocation);
    if (std::strcmp(name, "glUniform1i") == 0) return reinterpret_cast<PROC>(&pnt_glUniform1i);
    if (std::strcmp(name, "glUniform1f") == 0) return reinterpret_cast<PROC>(&pnt_glUniform1f);
    if (std::strcmp(name, "glUniform4f") == 0) return reinterpret_cast<PROC>(&pnt_glUniform4f);
    if (std::strcmp(name, "glUniformMatrix4fv") == 0) return reinterpret_cast<PROC>(&pnt_glUniformMatrix4fv);
    if (std::strcmp(name, "glGetUniformBlockIndex") == 0) return reinterpret_cast<PROC>(&pnt_glGetUniformBlockIndex);
    if (std::strcmp(name, "glUniformBlockBinding") == 0) return reinterpret_cast<PROC>(&pnt_glUniformBlockBinding);
    if (std::strcmp(name, "glBindBufferBase") == 0) return reinterpret_cast<PROC>(&pnt_glBindBufferBase);
    if (std::strcmp(name, "glGenFramebuffers") == 0) return reinterpret_cast<PROC>(&pnt_glGenFramebuffers);
    if (std::strcmp(name, "glDeleteFramebuffers") == 0) return reinterpret_cast<PROC>(&pnt_glDeleteFramebuffers);
    if (std::strcmp(name, "glBindFramebuffer") == 0) return reinterpret_cast<PROC>(&pnt_glBindFramebuffer);
    if (std::strcmp(name, "glFramebufferTexture2D") == 0) return reinterpret_cast<PROC>(&pnt_glFramebufferTexture2D);
    return nullptr;
}

}  // extern "C"
