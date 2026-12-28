// Clean-room contract for forwarding Windows `opengl32.dll` entry points to `pntgl.dll`
// once the kernel exposes `\\.\pipe\pntgl` and the app ships `pntgl --serve`.
#pragma once

namespace pntgl::icd {

// Named pipe endpoint used by `pntgl.dll` to reach `pn::win32k::gl_exchange()`.
inline constexpr const char* kPipePath = "\\\\.\\pipe\\pntgl";
inline constexpr const char16_t* kPipeName = u"pntgl";

// Core WGL exports that an `opengl32.dll` forwarder routes to `pntgl.dll`.
inline constexpr const char* kForwardedWglExports[] = {
    "wglCreateContext",
    "wglCreateContextAttribsARB",
    "wglDeleteContext",
    "wglGetCurrentContext",
    "wglGetCurrentDC",
    "wglGetExtensionsStringARB",
    "wglGetProcAddress",
    "wglMakeCurrent",
    "SwapBuffers",
};

}  // namespace pntgl::icd
