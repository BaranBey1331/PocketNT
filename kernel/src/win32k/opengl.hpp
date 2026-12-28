// Kernel-side OpenGL daemon launcher & PTGL transport helper (mirrors win32k/vulkan.hpp).
#pragma once

#include <cstddef>
#include <vector>

#include "../nt.hpp"

namespace pn::win32k {

// Spawns `pntgl --serve` lazily if not running and returns true when the daemon pipe is healthy.
bool gl_ensure_daemon();

// Sends one framed PTGL command to `pntgl --serve` and fills `out_resp` with the framed response.
NTSTATUS gl_exchange(const void* req, size_t req_size, std::vector<u8>& out_resp);

// Cleanly stops the `pntgl --serve` daemon and closes its host descriptors.
void gl_shutdown_daemon();

}  // namespace pn::win32k
