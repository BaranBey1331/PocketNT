// Windows-side pntgl.dll: forwards WGL / OpenGL 3.2+ calls over the PTGL pipe transport
// to Android's native libEGL/libGLESv3 daemon (`pntgl --serve`).
// Never spoofs OpenGL 3.2+ when the daemon is unavailable or the GPU lacks ES 3.0+.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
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

BOOL WINAPI wglMakeCurrent(HDC, HGLRC hglrc) {
    std::lock_guard lk(g_mu);
    auto* c = ensure_client();
    if (!c) return FALSE;
    const uint32_t ctx = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hglrc));
    return c->make_current(ctx) ? TRUE : FALSE;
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
    if (std::strcmp(name, "glBindVertexArray") == 0) return reinterpret_cast<PROC>(&pnt_glBindVertexArray);
    return nullptr;
}

}  // extern "C"
