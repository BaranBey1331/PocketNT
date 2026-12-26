// Physical-device capability probing, vendor identification, and driver quirk policy for pntgpu.
// Keeps vendor-specific workarounds (Samsung Xclipse / Exynos SPAL, Qualcomm Adreno, ARM Mali,
// Imagination PowerVR) isolated from command recording in server.cpp.
#pragma once
#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace gpu {

using u32 = uint32_t;
using u64 = uint64_t;

enum class Vendor : uint8_t {
    Unknown,
    SamsungXclipse,      // Exynos 2200 / 2400 / 2400e / 2500 / 1480 / 1580 (AMD RDNA, SPAL driver)
    QualcommAdreno,
    ArmMali,
    ImaginationPowerVR,
};

const char* vendor_name(Vendor v);

struct DeviceCaps {
    Vendor vendor = Vendor::Unknown;
    u32 vendor_id = 0;
    u32 device_id = 0;
    u32 api_version = 0;
    u32 driver_version = 0;
    VkDriverId driver_id = VK_DRIVER_ID_MAX_ENUM;
    char device_name[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE] = {};
    char driver_name[VK_MAX_DRIVER_NAME_SIZE] = {};
    char driver_info[VK_MAX_DRIVER_INFO_SIZE] = {};

    // Core / extension capabilities used by server.cpp
    bool dynamic_rendering = false;
    bool synchronization2 = false;
    bool null_descriptor = false;
    bool transform_feedback = false;
    bool stream_queries = false;
    bool vertex_divisor = false;
    bool custom_border = false;
    bool maintenance5 = false;

    // Format fallbacks (applied to formats.hpp globals)
    bool d24_as_d32s8 = false;  // AMD/RDNA-based GPUs (e.g. Xclipse) omit D24_UNORM_S8_UINT
    std::array<bool, 8> decode_bc{};  // indexed by BC family, 4 through 7
    bool has_bc123 = false;     // native BC1 / BC2 / BC3 sampled support

    bool dma_buf = false;
    VkDeviceSize host_alignment = 0;  // zero when host import is unavailable

    // Limits
    u32 max_samples = 0;
    u64 non_coherent_atom = 1;
    u64 timestamp_frequency = 0;

    static Vendor detect_vendor(u32 vendor_id, VkDriverId driver_id, const char* device_name);

    void query_formats(VkPhysicalDevice physical);

    // Typeless resources and their views need the same Vulkan format class.
    template<class Supported>
    void query_bc(Supported supports) {
        has_bc123 = supports(VK_FORMAT_BC1_RGBA_UNORM_BLOCK) && supports(VK_FORMAT_BC1_RGBA_SRGB_BLOCK) &&
                    supports(VK_FORMAT_BC2_UNORM_BLOCK) && supports(VK_FORMAT_BC2_SRGB_BLOCK) &&
                    supports(VK_FORMAT_BC3_UNORM_BLOCK) && supports(VK_FORMAT_BC3_SRGB_BLOCK);
        decode_bc[4] = !supports(VK_FORMAT_BC4_UNORM_BLOCK) || !supports(VK_FORMAT_BC4_SNORM_BLOCK);
        decode_bc[5] = !supports(VK_FORMAT_BC5_UNORM_BLOCK) || !supports(VK_FORMAT_BC5_SNORM_BLOCK);
        decode_bc[6] = !supports(VK_FORMAT_BC6H_UFLOAT_BLOCK) || !supports(VK_FORMAT_BC6H_SFLOAT_BLOCK);
        decode_bc[7] = !supports(VK_FORMAT_BC7_UNORM_BLOCK) || !supports(VK_FORMAT_BC7_SRGB_BLOCK);
    }
    void apply_format_globals() const;

    static u32 find_memory(const VkPhysicalDeviceMemoryProperties& mem, u32 bits,
                           VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid = 0);
    static u32 pick_arena_memory(const VkPhysicalDeviceMemoryProperties& mem, u32 bits, bool readback, bool host_import);

    void print_probe(FILE* out) const;
    void log_summary(const VkPhysicalDeviceMemoryProperties& mem, void (*log_fn)(const char*, ...)) const;
};

}  // namespace gpu
