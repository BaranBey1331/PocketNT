#include "caps.hpp"

#include <algorithm>
#include <cstring>

#include "formats.hpp"

namespace gpu {

namespace {

bool contains_icase(const char* hay, const char* needle) {
    if (!hay || !needle) return false;
    size_t n = std::strlen(needle);
    for (; *hay; ++hay) {
        size_t i = 0;
        while (i < n && hay[i]) {
            char a = hay[i], b = needle[i];
            if (a >= 'A' && a <= 'Z') a = char(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = char(b - 'A' + 'a');
            if (a != b) break;
            ++i;
        }
        if (i == n) return true;
    }
    return false;
}

}  // namespace

const char* vendor_name(Vendor v) {
    switch (v) {
    case Vendor::SamsungXclipse: return "Samsung Xclipse";
    case Vendor::QualcommAdreno: return "Qualcomm Adreno";
    case Vendor::ArmMali: return "ARM Mali";
    case Vendor::ImaginationPowerVR: return "Imagination PowerVR";
    default: return "Unknown";
    }
}

Vendor DeviceCaps::detect_vendor(u32 vendor_id, VkDriverId driver_id, const char* device_name) {
    if (vendor_id == 0x144d || driver_id == VK_DRIVER_ID_SAMSUNG_PROPRIETARY || contains_icase(device_name, "xclipse"))
        return Vendor::SamsungXclipse;
    if (vendor_id == 0x5143 || contains_icase(device_name, "adreno"))
        return Vendor::QualcommAdreno;
    if (vendor_id == 0x13b5 || contains_icase(device_name, "mali"))
        return Vendor::ArmMali;
    if (vendor_id == 0x1010 || contains_icase(device_name, "powervr"))
        return Vendor::ImaginationPowerVR;
    return Vendor::Unknown;
}

void DeviceCaps::query_formats(VkPhysicalDevice physical) {
    VkFormatProperties d24{}, d32s8{}, bc1{}, bc4{}, bc7{};
    vkGetPhysicalDeviceFormatProperties(physical, VK_FORMAT_D24_UNORM_S8_UINT, &d24);
    vkGetPhysicalDeviceFormatProperties(physical, VK_FORMAT_D32_SFLOAT_S8_UINT, &d32s8);
    d24_as_d32s8 = !(d24.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) &&
                   (d32s8.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT);

    vkGetPhysicalDeviceFormatProperties(physical, VK_FORMAT_BC1_RGBA_UNORM_BLOCK, &bc1);
    has_bc123 = (bc1.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;

    vkGetPhysicalDeviceFormatProperties(physical, VK_FORMAT_BC4_UNORM_BLOCK, &bc4);
    decode_rgtc = !(bc4.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);

    vkGetPhysicalDeviceFormatProperties(physical, VK_FORMAT_BC7_UNORM_BLOCK, &bc7);
    decode_bptc = !(bc7.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
}

void DeviceCaps::apply_format_globals() const {
    g_d24_as_d32s8 = d24_as_d32s8;
    g_decode_rgtc = decode_rgtc;
    g_decode_bptc = decode_bptc;
}

u32 DeviceCaps::find_memory(const VkPhysicalDeviceMemoryProperties& mem, u32 bits,
                            VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid) {
    // Pass 1 avoids protected / lazy / caller-avoided memory; pass 2 relaxes that filter.
    for (int pass = 0; pass < 2; ++pass)
        for (u32 i = 0; i < mem.memoryTypeCount; ++i) {
            auto f = mem.memoryTypes[i].propertyFlags;
            if ((bits >> i & 1) && (f & want) == want &&
                (pass || !(f & (avoid | VK_MEMORY_PROPERTY_PROTECTED_BIT | VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT))))
                return i;
        }
    return ~0u;
}

u32 DeviceCaps::pick_arena_memory(const VkPhysicalDeviceMemoryProperties& mem, u32 bits, bool want_cached) {
    u32 t = ~0u;
    if (want_cached) t = find_memory(mem, bits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    if (t == ~0u) t = find_memory(mem, bits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    if (t == ~0u) t = find_memory(mem, bits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (t == ~0u) t = find_memory(mem, bits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    return t;
}

void DeviceCaps::print_probe(FILE* out) const {
    fprintf(out, "gpu %s\nvulkan %u.%u.%u\ndriver %x\n", device_name,
            VK_API_VERSION_MAJOR(api_version), VK_API_VERSION_MINOR(api_version), VK_API_VERSION_PATCH(api_version),
            driver_version);
    fprintf(out, "vendor %s (0x%x:0x%x)\n", vendor_name(vendor), vendor_id, device_id);
    if (driver_name[0] || driver_info[0])
        fprintf(out, "driver_info %s (%s)\n", driver_name, driver_info);
    fprintf(out, "fallbacks d24s8=%s rgtc=%s bptc=%s bc123=%s\n",
            d24_as_d32s8 ? "d32s8" : "native",
            decode_rgtc ? "cpu" : "native",
            decode_bptc ? "cpu" : "native",
            has_bc123 ? "native" : "none");
    fflush(out);
}

void DeviceCaps::log_summary(const VkPhysicalDeviceMemoryProperties& mem, void (*log_fn)(const char*, ...)) const {
    log_fn("[gpu] %s [%s] (vendor %x device %x), Vulkan %u.%u.%u, driver %x (%s: %s)",
           device_name, vendor_name(vendor), vendor_id, device_id,
           VK_API_VERSION_MAJOR(api_version), VK_API_VERSION_MINOR(api_version), VK_API_VERSION_PATCH(api_version),
           driver_version, driver_name, driver_info);
    log_fn("[gpu] features: dynamic_rendering=%d null_desc=%d xfb=%d stream_q=%d divisor=%d border=%d m5=%d",
           dynamic_rendering, null_descriptor, transform_feedback, stream_queries,
           vertex_divisor, custom_border, maintenance5);
    log_fn("[gpu] formats: d24_as_d32s8=%d bc123=%d decode_rgtc=%d decode_bptc=%d",
           d24_as_d32s8, has_bc123, decode_rgtc, decode_bptc);
    for (u32 i = 0; i < mem.memoryHeapCount; ++i)
        log_fn("[gpu] memory heap %u: %llu MB, flags %x", i, (unsigned long long)(mem.memoryHeaps[i].size >> 20), u32(mem.memoryHeaps[i].flags));
    for (u32 i = 0; i < mem.memoryTypeCount; ++i)
        log_fn("[gpu] memory type %u: flags %x, heap %u", i, u32(mem.memoryTypes[i].propertyFlags), mem.memoryTypes[i].heapIndex);
}

}  // namespace gpu
