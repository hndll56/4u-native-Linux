// The machine's Vulkan devices by name, for the GPU choice (the runtime takes it from MH4N_VULKAN_DEVICE).
#pragma once
#include <string>
#include <vector>

namespace linux_port {
std::vector<std::string> VulkanDeviceNames();  // empty when there is no Vulkan loader or driver
}
