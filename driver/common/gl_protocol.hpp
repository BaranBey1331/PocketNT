// Clean-room wire protocol for PocketNT's OpenGL 3.2+ bridge (pntgl).
// Connects a future Windows WGL / OpenGL ICD client to Android's EGL + OpenGL ES 3.x daemon
// using fixed-size, explicitly padded little-endian messages (same pattern as vk_protocol.hpp).
#pragma once

#include <cstddef>
#include <cstdint>

namespace pntgl::proto {

constexpr uint32_t kMagic = 0x4C475450u;  // "PTGL" little-endian
constexpr uint32_t kVersion = 1u;
constexpr uint32_t kMaxPayloadBytes = 64u * 1024u;  // 64 KiB max chunk per command/response
constexpr uint32_t kStringCap = 128u;

enum class Op : uint32_t {
    Ping = 1,
    GetCaps = 2,
    CreateContext = 3,
    DestroyContext = 4,
    MakeCurrent = 5,
    GetString = 6,
    GetIntegerv = 7,
    GetError = 8,
    Viewport = 9,
    ClearColor = 10,
    Clear = 11,
    Finish = 12,
    Flush = 13,
    CreateShader = 14,
    DeleteShader = 15,
    ShaderSource = 16,
    CompileShader = 17,
    CreateProgram = 18,
    DeleteProgram = 19,
    AttachShader = 20,
    LinkProgram = 21,
    UseProgram = 22,
    GenBuffers = 23,
    DeleteBuffers = 24,
    BindBuffer = 25,
    BufferData = 26,
    GenVertexArrays = 27,
    DeleteVertexArrays = 28,
    BindVertexArray = 29,
    EnableVertexAttribArray = 30,
    VertexAttribPointer = 31,
    DrawArrays = 32,
    DrawElements = 33,
    ReadPixels = 34,
};

enum class Status : int32_t {
    Ok = 0,
    InvalidArg = -1,
    InvalidOp = -2,
    OutOfMemory = -3,
    BadContext = -4,
    CompileError = -5,
    LinkError = -6,
    Unsupported = -7,
    DeviceLost = -8,
};

enum class ProfileMask : uint32_t {
    Core = 1u << 0,
    Compatibility = 1u << 1,
};

struct CommandHeader {
    uint32_t magic;
    uint32_t version;
    Op op;
    uint32_t size;  // Total bytes including this header and any trailing payload
    uint32_t context;
    uint32_t reserved;
};
static_assert(sizeof(CommandHeader) == 24);

struct ResponseHeader {
    uint32_t magic;
    uint32_t version;
    Status status;
    uint32_t size;  // Total bytes including this header and any trailing payload
};
static_assert(sizeof(ResponseHeader) == 16);

struct CapsResponse {
    ResponseHeader hdr;
    int32_t gles_major;
    int32_t gles_minor;
    int32_t gl_major;  // Honestly mapped desktop OpenGL version (0 if < GLES 3.0)
    int32_t gl_minor;
    int32_t max_texture_size;
    int32_t max_ubo_size;
    int32_t max_vertex_attribs;
    int32_t max_draw_buffers;
    int32_t max_combined_tex_units;
    int32_t max_samples;
    uint32_t flags;  // bit 0: gl_32_capable
    uint32_t reserved;
    char vendor[kStringCap];
    char renderer[kStringCap];
    char version[kStringCap];
    char glsl[kStringCap];
};
static_assert(sizeof(CapsResponse) == 16 + 48 + 4 * kStringCap);

struct CreateContextRequest {
    CommandHeader hdr;
    int32_t req_major;  // e.g. 3
    int32_t req_minor;  // e.g. 2 or 3
    uint32_t profile_mask;
    uint32_t width;
    uint32_t height;
    uint32_t share_context;
};
static_assert(sizeof(CreateContextRequest) == 48);

struct HandleRequest {
    CommandHeader hdr;
    uint32_t handle;
    uint32_t arg0;
};
static_assert(sizeof(HandleRequest) == 32);

struct HandleResponse {
    ResponseHeader hdr;
    uint32_t handle;
    uint32_t reserved;
};
static_assert(sizeof(HandleResponse) == 24);

struct ViewportRequest {
    CommandHeader hdr;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
};
static_assert(sizeof(ViewportRequest) == 40);

struct ClearColorRequest {
    CommandHeader hdr;
    float r;
    float g;
    float b;
    float a;
};
static_assert(sizeof(ClearColorRequest) == 40);

struct ClearRequest {
    CommandHeader hdr;
    uint32_t mask;
    uint32_t reserved;
};
static_assert(sizeof(ClearRequest) == 32);

struct ShaderSourceRequest {
    CommandHeader hdr;
    uint32_t shader;
    uint32_t byte_length;  // Follows immediately after this struct
};
static_assert(sizeof(ShaderSourceRequest) == 32);

struct AttachShaderRequest {
    CommandHeader hdr;
    uint32_t program;
    uint32_t shader;
};
static_assert(sizeof(AttachShaderRequest) == 32);

struct BufferDataRequest {
    CommandHeader hdr;
    uint32_t target;
    uint32_t usage;
    uint32_t byte_length;  // Optional payload follows immediately
    uint32_t reserved;
};
static_assert(sizeof(BufferDataRequest) == 40);

struct VertexAttribPointerRequest {
    CommandHeader hdr;
    uint32_t index;
    int32_t size;
    uint32_t type;
    uint32_t normalized;
    int32_t stride;
    uint32_t offset;
};
static_assert(sizeof(VertexAttribPointerRequest) == 48);

struct DrawArraysRequest {
    CommandHeader hdr;
    uint32_t mode;
    int32_t first;
    int32_t count;
    uint32_t reserved;
};
static_assert(sizeof(DrawArraysRequest) == 40);

struct DrawElementsRequest {
    CommandHeader hdr;
    uint32_t mode;
    int32_t count;
    uint32_t type;
    uint32_t offset;
};
static_assert(sizeof(DrawElementsRequest) == 40);

struct ReadPixelsRequest {
    CommandHeader hdr;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    uint32_t format;
    uint32_t type;
};
static_assert(sizeof(ReadPixelsRequest) == 48);

constexpr uint32_t kCapGl32 = 1u << 0;

constexpr size_t min_command_size(Op op) {
    switch (op) {
        case Op::Ping:
        case Op::GetCaps:
        case Op::GetError:
        case Op::Finish:
        case Op::Flush:
        case Op::CreateProgram:
        case Op::GenBuffers:
        case Op::GenVertexArrays:
            return sizeof(CommandHeader);
        case Op::CreateContext:
            return sizeof(CreateContextRequest);
        case Op::DestroyContext:
        case Op::MakeCurrent:
        case Op::GetString:
        case Op::GetIntegerv:
        case Op::CreateShader:
        case Op::DeleteShader:
        case Op::CompileShader:
        case Op::DeleteProgram:
        case Op::LinkProgram:
        case Op::UseProgram:
        case Op::DeleteBuffers:
        case Op::BindBuffer:
        case Op::DeleteVertexArrays:
        case Op::BindVertexArray:
        case Op::EnableVertexAttribArray:
            return sizeof(HandleRequest);
        case Op::Viewport:
            return sizeof(ViewportRequest);
        case Op::ClearColor:
            return sizeof(ClearColorRequest);
        case Op::Clear:
            return sizeof(ClearRequest);
        case Op::ShaderSource:
            return sizeof(ShaderSourceRequest);
        case Op::AttachShader:
            return sizeof(AttachShaderRequest);
        case Op::BufferData:
            return sizeof(BufferDataRequest);
        case Op::VertexAttribPointer:
            return sizeof(VertexAttribPointerRequest);
        case Op::DrawArrays:
            return sizeof(DrawArraysRequest);
        case Op::DrawElements:
            return sizeof(DrawElementsRequest);
        case Op::ReadPixels:
            return sizeof(ReadPixelsRequest);
    }
    return 0;
}

}  // namespace pntgl::proto
