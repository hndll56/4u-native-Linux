#include "vulkan_devices.h"

#include <SDL3/SDL.h>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

namespace linux_port {

std::vector<std::string> VulkanDeviceNames() {
    std::vector<std::string> names;
    SDL_SharedObject* lib = SDL_LoadObject("libvulkan.so.1");
    if (lib == nullptr) return names;
    const auto proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_LoadFunction(lib, "vkGetInstanceProcAddr"));
    const auto create = proc ? reinterpret_cast<PFN_vkCreateInstance>(proc(nullptr, "vkCreateInstance")) : nullptr;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, nullptr, 0, nullptr, 0, nullptr};
    VkInstance instance = VK_NULL_HANDLE;
    if (create && create(&info, nullptr, &instance) == VK_SUCCESS) {
        const auto list = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(proc(instance, "vkEnumeratePhysicalDevices"));
        const auto props = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(proc(instance, "vkGetPhysicalDeviceProperties"));
        const auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(proc(instance, "vkDestroyInstance"));
        uint32_t count = 0;
        list(instance, &count, nullptr);
        std::vector<VkPhysicalDevice> devices(count);
        list(instance, &count, devices.data());
        for (uint32_t i = 0; i < count; ++i) {
            VkPhysicalDeviceProperties p{};
            props(devices[i], &p);
            names.emplace_back(p.deviceName);
        }
        destroy(instance, nullptr);
    }
    SDL_UnloadObject(lib);
    return names;
}

}  // namespace linux_port
