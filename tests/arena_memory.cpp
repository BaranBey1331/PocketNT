// Synthetic memory types to exercise the fallback policy without a particular GPU.
#include "../driver/gpu/caps.hpp"
#include <cassert>

int main() {
    using namespace gpu;
    VkPhysicalDeviceMemoryProperties m{};
    m.memoryTypeCount = 5;
    constexpr auto visible = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    constexpr auto coherent = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    constexpr auto cached = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    m.memoryTypes[0].propertyFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    m.memoryTypes[1].propertyFlags = visible | cached;
    m.memoryTypes[2].propertyFlags = visible | coherent | cached;
    m.memoryTypes[3].propertyFlags = visible | coherent;
    m.memoryTypes[4].propertyFlags = VK_MEMORY_PROPERTY_PROTECTED_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    auto pick = DeviceCaps::pick_arena_memory;
    assert(pick(m, 1, true, false) == ~0u);
    assert(pick(m, 2, true, false) == 1);
    assert(pick(m, 2, false, false) == ~0u);
    assert(pick(m, 2, true, true) == ~0u);
    assert(pick(m, 15, true, true) == 2);
    assert(pick(m, 15, false, true) == 3);
    assert(pick(m, 4, false, false) == 2);
    assert(DeviceCaps::find_memory(m, 16, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) == ~0u);
}
