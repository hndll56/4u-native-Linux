#include "zero_copy.h"

#define VK_NO_PROTOTYPES
#include <SDL3/SDL_vulkan.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include "graphics_pipeline.h"
#include "post_fx.h"
#include "third_party/smaa/AreaTex.h"
#include "third_party/smaa/SearchTex.h"

namespace linux_port {
namespace {

#define MH4U_VK_INSTANCE(X)                                                                                          \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkEnumerateDeviceExtensionProperties)                       \
    X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceQueueFamilyProperties)                                    \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceSurfaceSupportKHR)                                   \
    X(vkGetPhysicalDeviceImageFormatProperties2) X(vkGetPhysicalDeviceFormatProperties) X(vkCreateDevice)            \
    X(vkGetDeviceProcAddr)

#define MH4U_VK_DEVICE(X)                                                                                            \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkQueueSubmit) X(vkCreateImage) X(vkDestroyImage)   \
    X(vkGetImageMemoryRequirements) X(vkAllocateMemory) X(vkFreeMemory) X(vkBindImageMemory) X(vkCreateImageView)    \
    X(vkDestroyImageView) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements)                      \
    X(vkBindBufferMemory) X(vkMapMemory) X(vkCreateSampler) X(vkDestroySampler) X(vkCreateRenderPass)                \
    X(vkDestroyRenderPass) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) X(vkCreateShaderModule)                    \
    X(vkDestroyShaderModule) X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout)                          \
    X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) X(vkCreateGraphicsPipelines) X(vkDestroyPipeline)           \
    X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets)       \
    X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer)               \
    X(vkEndCommandBuffer) X(vkResetCommandBuffer) X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences)              \
    X(vkResetFences) X(vkGetFenceStatus) X(vkCmdPipelineBarrier) X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass)       \
    X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdDraw)              \
    X(vkCmdBlitImage) X(vkCmdCopyBufferToImage) X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkCmdResetQueryPool)    \
    X(vkCmdWriteTimestamp) X(vkGetQueryPoolResults)

constexpr VkFormat kFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr int kFrames = 3;          // submissions in flight
constexpr int kMaxSteps = 10;       // (PlanFx makes at most 7)
constexpr int kInput = kFxSlots;    // the slot of the copied / resized input
constexpr std::size_t kMaxImports = 24;  // (the renderer keeps 16 buffers at most; sizes change now and then)
constexpr std::uint64_t kWaitNs = 100'000'000;
// An unfinished picture while there is one to show: only a short wait. After kMaxMisses in a row the long one again,
// so a renderer that is always a little behind the window cannot leave the screen standing.
constexpr std::uint64_t kPollNs = 2'000'000;
constexpr int kMaxMisses = 2;
constexpr VkDeviceSize kBlock = 256;  // a uniform block's stride (>= minUniformBufferOffsetAlignment everywhere)

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    int w = 0, h = 0;
};
struct Target : Image {
    SDL_Texture* texture = nullptr;  // SDL's view of it, when it has been shown
};
struct Import : Image {
    std::uint64_t used = 0;
    bool linear = false;
    std::uint64_t size = 0;
};
struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* at = nullptr;
    VkDeviceSize size = 0;
};
struct Frame {
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    Buffer uniforms, staging;
    VkDescriptorSet textures[kMaxSteps] = {}, blocks[kMaxSteps] = {};
    std::shared_ptr<const mh4n::present::SharedPicture> held;  // until the fence
    bool timed = false;
    std::uint64_t serial = 0;  // of its last submission
};
// What the passes read first.
struct Source {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    int w = 0, h = 0;  // the whole image
    int x = 0, y = 0, part_w = 0, part_h = 0;
};

bool Contains(std::string text, std::string part) {
    for (std::string* s : {&text, &part}) {
        for (char& c : *s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text.find(part) != std::string::npos;
}

}  // namespace

struct ZeroCopy::Impl {
#define MH4U_VK_MEMBER(name) PFN_##name name = nullptr;
    MH4U_VK_INSTANCE(MH4U_VK_MEMBER)
    MH4U_VK_DEVICE(MH4U_VK_MEMBER)
#undef MH4U_VK_MEMBER

    bool library = false;
    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    std::uint32_t family = 0;
    VkPhysicalDeviceMemoryProperties memory{};
    std::uint8_t device_uuid[16] = {}, driver_uuid[16] = {};
    std::string name;
    double tick_ns = 0;  // 0: no timestamps
    int max_dim = 4096;

    SDL_Renderer* renderer = nullptr;
    VkRenderPass pass = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout empty_layout = VK_NULL_HANDLE, texture_layout = VK_NULL_HANDLE, block_layout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipelines[kFxPasses] = {};
    VkDescriptorPool descriptors = VK_NULL_HANDLE;
    VkCommandPool commands = VK_NULL_HANDLE;
    VkQueryPool queries = VK_NULL_HANDLE;
    Frame frames[kFrames];
    int next = 0;
    // Submissions made, and known to have finished. A replaced image waits in `retired` until a submission made after
    // it was let go has finished (a fence covers everything earlier on the queue, SDL's draws too).
    std::uint64_t submitted = 0, completed = 0;
    std::vector<std::pair<std::uint64_t, Image>> retired;
    int misses = 0;  // pictures in a row that were not finished
    Image area, search;
    Image upload;  // pixels given by the CPU, at their own size
    Target targets[kFxSlots + 1];
    std::unordered_map<std::uint64_t, Import> imports;  // by SharedPicture::BufferId

    // What the output shows: the same again costs nothing. (A weak_ptr keeps the address from being reused.)
    std::weak_ptr<const void> shown_of;
    // Pixels are held: the display takes an unheld buffer back and writes the next screen into the same object.
    std::shared_ptr<const std::vector<std::uint8_t>> shown_pixels;
    std::vector<std::uint8_t> shown_key;
    SDL_Texture* output = nullptr;
    int internal_w = 0, internal_h = 0;
    std::uint64_t tick = 0;
    bool import_failed = false, lost = false;
    Stats stats;

    bool Check(VkResult r, const char* what) {
        if (r == VK_SUCCESS) return true;
        if (r == VK_ERROR_DEVICE_LOST) lost = true;
        SDL_Log("zero-copy: %s failed (%d)", what, static_cast<int>(r));
        return false;
    }

    std::uint32_t MemoryType(std::uint32_t bits, VkMemoryPropertyFlags want) const {
        for (std::uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
            if ((bits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & want) == want) return i;
        }
        return ~0u;
    }

    bool MakeDevice(SDL_Window* window, std::string* why);
    bool MakeObjects(std::string* why);
    bool MakeImage(Image& out, int w, int h, VkFormat format, VkImageUsageFlags usage);
    void Destroy(Image& image);
    void Retire(Image& image) {
        if (image.image) retired.emplace_back(submitted + 1, image);
        image = {};
    }
    bool MakeBuffer(Buffer& out, VkDeviceSize size, VkBufferUsageFlags usage);
    void Destroy(Buffer& buffer);
    bool EnsureTarget(int slot, int w, int h);
    void DropTarget(Target& target);
    Import* ImportOf(const mh4n::present::SharedPicture& picture);
    Frame* Begin();
    bool Submit(Frame& frame);
    void Barrier(VkCommandBuffer c, VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src,
                 VkAccessFlags dst, VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage,
                 std::uint32_t src_family = VK_QUEUE_FAMILY_IGNORED, std::uint32_t dst_family = VK_QUEUE_FAMILY_IGNORED);
    void Upload(VkCommandBuffer c, const Buffer& from, VkImage to, int w, int h);
    bool Run(Frame& frame, const Source& source, int in_w, int in_h, const std::vector<FxStep>& plan,
             const Settings& settings, int* out_slot);
    SDL_Texture* Wrap(int slot);
    void Idle();
    // Pictures whose reading has finished go back to the renderer at once, not when their frame comes round again.
    void ReleaseRead() {
        for (Frame& f : frames) {
            if ((f.held || f.serial > completed) && vkGetFenceStatus(device, f.fence) == VK_SUCCESS) {
                f.held.reset();
                completed = std::max(completed, f.serial);
            }
        }
        Collect();
    }
    void Collect() {
        std::erase_if(retired, [&](auto& r) {
            if (r.first > completed) return false;
            Destroy(r.second);
            return true;
        });
    }
};

void ZeroCopy::Impl::Barrier(VkCommandBuffer c, VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src,
                             VkAccessFlags dst, VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage,
                             std::uint32_t src_family, std::uint32_t dst_family) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = src, b.dstAccessMask = dst;
    b.oldLayout = from, b.newLayout = to;
    b.srcQueueFamilyIndex = src_family, b.dstQueueFamilyIndex = dst_family;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(c, src_stage, dst_stage, 0, 0, nullptr, 0, nullptr, 1, &b);
}

bool ZeroCopy::Impl::MakeDevice(SDL_Window* window, std::string* why) {
    const auto fail = [&](std::string text) {
        if (why) *why = std::move(text);
        return false;
    };
    if (!SDL_Vulkan_LoadLibrary(nullptr)) return fail(SDL_GetError());
    library = true;
    const auto get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
    const auto create = get ? reinterpret_cast<PFN_vkCreateInstance>(get(nullptr, "vkCreateInstance")) : nullptr;
    Uint32 count = 0;
    const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&count);
    if (!create || !extensions) return fail("no Vulkan loader or surface support");
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = count;
    info.ppEnabledExtensionNames = extensions;
    if (create(&info, nullptr, &instance) != VK_SUCCESS) return fail("no Vulkan 1.1 instance");
#define MH4U_VK_LOAD(n) n = reinterpret_cast<PFN_##n>(get(instance, #n));
    MH4U_VK_INSTANCE(MH4U_VK_LOAD)
#undef MH4U_VK_LOAD
    if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &surface)) return fail(SDL_GetError());

    // The GPU: the renderer's own choice as far as it can be known before its first picture (MH4N_VULKAN_DEVICE, else
    // discrete, integrated, virtual, CPU). A different one is caught at the import by the UUIDs.
    const char* wanted = std::getenv("MH4N_VULKAN_DEVICE");
    std::uint32_t n = 0;
    vkEnumeratePhysicalDevices(instance, &n, nullptr);
    std::vector<VkPhysicalDevice> devices(n);
    vkEnumeratePhysicalDevices(instance, &n, devices.data());
    int best = -1;
    std::vector<std::string> enable;
    for (VkPhysicalDevice d : devices) {
        VkPhysicalDeviceIDProperties ids{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
        VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, &ids};
        VkPhysicalDeviceProperties2 p{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver};
        vkGetPhysicalDeviceProperties2(d, &p);
        if (p.properties.apiVersion < VK_API_VERSION_1_1) continue;
        const std::string label = std::string(p.properties.deviceName) + " (" + driver.driverName + ")";
        if (wanted && *wanted && !Contains(label, wanted)) continue;
        std::uint32_t e = 0;
        vkEnumerateDeviceExtensionProperties(d, nullptr, &e, nullptr);
        std::vector<VkExtensionProperties> have(e);
        vkEnumerateDeviceExtensionProperties(d, nullptr, &e, have.data());
        const auto has = [&](const char* ext) {
            return std::any_of(have.begin(), have.end(),
                               [&](const VkExtensionProperties& x) { return std::strcmp(x.extensionName, ext) == 0; });
        };
        if (!has(VK_KHR_SWAPCHAIN_EXTENSION_NAME) || !has("VK_KHR_external_memory_fd")) continue;
        std::uint32_t q = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(d, &q, nullptr);
        std::vector<VkQueueFamilyProperties> families(q);
        vkGetPhysicalDeviceQueueFamilyProperties(d, &q, families.data());
        std::uint32_t chosen = q;
        for (std::uint32_t i = 0; i < q && chosen == q; ++i) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(d, i, surface, &present);
            if (present && (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) chosen = i;
        }
        if (chosen == q) continue;
        const VkPhysicalDeviceType type = p.properties.deviceType;
        const int rank = type == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 4
                         : type == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 3
                         : type == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU    ? 2
                                                                          : 1;
        if (rank <= best) continue;
        best = rank;
        physical = d;
        family = chosen;
        name = label;
        std::memcpy(device_uuid, ids.deviceUUID, 16);
        std::memcpy(driver_uuid, ids.driverUUID, 16);
        max_dim = static_cast<int>(p.properties.limits.maxImageDimension2D);
        tick_ns = families[chosen].timestampValidBits ? p.properties.limits.timestampPeriod : 0.0;
        // (the last four: what SDL's renderer enables on a device of its own)
        enable = {VK_KHR_SWAPCHAIN_EXTENSION_NAME, "VK_KHR_external_memory_fd"};
        for (const char* ext : {"VK_KHR_sampler_ycbcr_conversion", "VK_KHR_maintenance1", "VK_KHR_bind_memory2",
                                "VK_KHR_get_memory_requirements2"}) {
            if (has(ext)) enable.emplace_back(ext);
        }
    }
    if (!physical) return fail("no GPU that presents to this window and imports memory fds");
    std::vector<const char*> names;
    for (const std::string& s : enable) names.push_back(s.c_str());
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueFamilyIndex = family, q.queueCount = 1, q.pQueuePriorities = &priority;
    VkDeviceCreateInfo d{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    d.queueCreateInfoCount = 1, d.pQueueCreateInfos = &q;
    d.enabledExtensionCount = static_cast<std::uint32_t>(names.size()), d.ppEnabledExtensionNames = names.data();
    if (vkCreateDevice(physical, &d, nullptr, &device) != VK_SUCCESS) return fail("the device was refused");
#define MH4U_VK_LOAD(n)                                                    \
    n = reinterpret_cast<PFN_##n>(vkGetDeviceProcAddr(device, #n));        \
    if (!n) return fail("a Vulkan function is missing: " #n);
    MH4U_VK_DEVICE(MH4U_VK_LOAD)
#undef MH4U_VK_LOAD
    vkGetDeviceQueue(device, family, 0, &queue);
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    return true;
}

bool ZeroCopy::Impl::MakeImage(Image& out, int w, int h, VkFormat format, VkImageUsageFlags usage) {
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h), 1};
    info.mipLevels = info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    if (!Check(vkCreateImage(device, &info, nullptr, &out.image), "vkCreateImage")) return false;
    VkMemoryRequirements needs{};
    vkGetImageMemoryRequirements(device, out.image, &needs);
    VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocate.allocationSize = needs.size;
    allocate.memoryTypeIndex = MemoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (allocate.memoryTypeIndex == ~0u) allocate.memoryTypeIndex = MemoryType(needs.memoryTypeBits, 0);
    if (allocate.memoryTypeIndex == ~0u ||
        !Check(vkAllocateMemory(device, &allocate, nullptr, &out.memory), "vkAllocateMemory") ||
        !Check(vkBindImageMemory(device, out.image, out.memory, 0), "vkBindImageMemory")) {
        return false;
    }
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = out.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    out.w = w, out.h = h;
    return Check(vkCreateImageView(device, &view, nullptr, &out.view), "vkCreateImageView");
}

void ZeroCopy::Impl::Destroy(Image& i) {
    if (i.framebuffer) vkDestroyFramebuffer(device, i.framebuffer, nullptr);
    if (i.view) vkDestroyImageView(device, i.view, nullptr);
    if (i.image) vkDestroyImage(device, i.image, nullptr);
    if (i.memory) vkFreeMemory(device, i.memory, nullptr);
    i = {};
}

bool ZeroCopy::Impl::MakeBuffer(Buffer& out, VkDeviceSize size, VkBufferUsageFlags usage) {
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size, info.usage = usage;
    if (!Check(vkCreateBuffer(device, &info, nullptr, &out.buffer), "vkCreateBuffer")) return false;
    VkMemoryRequirements needs{};
    vkGetBufferMemoryRequirements(device, out.buffer, &needs);
    VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocate.allocationSize = needs.size;
    allocate.memoryTypeIndex = MemoryType(
        needs.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    const bool ok = allocate.memoryTypeIndex != ~0u &&
                    Check(vkAllocateMemory(device, &allocate, nullptr, &out.memory), "vkAllocateMemory") &&
                    Check(vkBindBufferMemory(device, out.buffer, out.memory, 0), "vkBindBufferMemory") &&
                    Check(vkMapMemory(device, out.memory, 0, VK_WHOLE_SIZE, 0, &out.at), "vkMapMemory");
    if (ok) {
        out.size = size;  // (only a whole buffer has one: the caller keeps it while it is large enough)
    } else {
        Destroy(out);
    }
    return ok;
}

void ZeroCopy::Impl::Destroy(Buffer& b) {
    if (b.buffer) vkDestroyBuffer(device, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(device, b.memory, nullptr);  // (unmaps)
    b = {};
}

void ZeroCopy::Impl::Upload(VkCommandBuffer c, const Buffer& from, VkImage to, int w, int h) {
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h), 1};
    vkCmdCopyBufferToImage(c, from.buffer, to, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
}

bool ZeroCopy::Impl::MakeObjects(std::string* why) {
    const auto fail = [&](const char* text) {
        if (why) *why = text;
        return false;
    };
    VkAttachmentDescription color{};
    color.format = kFormat;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;  // (SMAA's edge pass discards where there is no edge)
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    const VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1, sub.pColorAttachments = &ref;
    // In: after whatever read the image before (the window's draw of the last frame, same queue). Out: sampled next.
    const VkSubpassDependency deps[2] = {
        {VK_SUBPASS_EXTERNAL, 0,
         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
         VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0},
        {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, 0}};
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = 1, rp.pAttachments = &color;
    rp.subpassCount = 1, rp.pSubpasses = &sub;
    rp.dependencyCount = 2, rp.pDependencies = deps;
    if (!Check(vkCreateRenderPass(device, &rp, nullptr, &pass), "vkCreateRenderPass")) return fail("render pass");

    VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    s.magFilter = s.minFilter = VK_FILTER_LINEAR;
    s.addressModeU = s.addressModeV = s.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (!Check(vkCreateSampler(device, &s, nullptr, &sampler), "vkCreateSampler")) return fail("sampler");

    // The shaders are written for SDL's GPU API: textures in set 2, uniform blocks in set 3.
    VkDescriptorSetLayoutBinding bindings[3];
    VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    if (!Check(vkCreateDescriptorSetLayout(device, &dl, nullptr, &empty_layout), "set layout")) return fail("layout");
    for (std::uint32_t i = 0; i < 3; ++i) {
        bindings[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    }
    dl.bindingCount = 3, dl.pBindings = bindings;
    if (!Check(vkCreateDescriptorSetLayout(device, &dl, nullptr, &texture_layout), "set layout")) return fail("layout");
    for (std::uint32_t i = 0; i < 2; ++i) bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    dl.bindingCount = 2;
    if (!Check(vkCreateDescriptorSetLayout(device, &dl, nullptr, &block_layout), "set layout")) return fail("layout");
    const VkDescriptorSetLayout sets[4] = {empty_layout, empty_layout, texture_layout, block_layout};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 4, pl.pSetLayouts = sets;
    if (!Check(vkCreatePipelineLayout(device, &pl, nullptr, &layout), "vkCreatePipelineLayout")) return fail("layout");

    const auto module = [&](const FxShader& code) {
        VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = code.bytes, info.pCode = code.words;
        VkShaderModule m = VK_NULL_HANDLE;
        Check(vkCreateShaderModule(device, &info, nullptr, &m), "vkCreateShaderModule");
        return m;
    };
    const VkShaderModule vertex = module(FxFullscreenVertex());
    bool ok = vertex != VK_NULL_HANDLE;
    for (int i = 0; ok && i < kFxPasses; ++i) {
        const VkShaderModule fragment = module(FxFragment(static_cast<FxPass>(i)));
        VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                     {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT, stages[0].module = vertex, stages[0].pName = "main";
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT, stages[1].module = fragment, stages[1].pName = "main";
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL, rs.cullMode = VK_CULL_MODE_NONE, rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState attachment{};
        attachment.colorWriteMask = 0xf;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1, cb.pAttachments = &attachment;
        const VkDynamicState dynamic[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 2, dy.pDynamicStates = dynamic;
        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount = 2, info.pStages = stages;
        info.pVertexInputState = &vi, info.pInputAssemblyState = &ia, info.pViewportState = &vp;
        info.pRasterizationState = &rs, info.pMultisampleState = &ms, info.pColorBlendState = &cb;
        info.pDynamicState = &dy, info.layout = layout, info.renderPass = pass;
        ok = fragment != VK_NULL_HANDLE &&
             Check(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipelines[i]), "pipeline");
        if (fragment) vkDestroyShaderModule(device, fragment, nullptr);
    }
    if (vertex) vkDestroyShaderModule(device, vertex, nullptr);
    if (!ok) return fail("a picture pass was refused");

    const VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kFrames * kMaxSteps * 3},
                                           {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kFrames * kMaxSteps * 2}};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets = kFrames * kMaxSteps * 2, dp.poolSizeCount = 2, dp.pPoolSizes = sizes;
    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cp.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, cp.queueFamilyIndex = family;
    if (!Check(vkCreateDescriptorPool(device, &dp, nullptr, &descriptors), "descriptor pool") ||
        !Check(vkCreateCommandPool(device, &cp, nullptr, &commands), "command pool")) {
        return fail("pools");
    }
    if (tick_ns > 0) {
        VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qp.queryType = VK_QUERY_TYPE_TIMESTAMP, qp.queryCount = kFrames * 2;
        if (vkCreateQueryPool(device, &qp, nullptr, &queries) != VK_SUCCESS) queries = VK_NULL_HANDLE;
    }
    for (Frame& f : frames) {
        VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ca.commandPool = commands, ca.commandBufferCount = 1;
        VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fc.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        if (!Check(vkAllocateCommandBuffers(device, &ca, &f.commands), "command buffer") ||
            !Check(vkCreateFence(device, &fc, nullptr, &f.fence), "fence") ||
            !MakeBuffer(f.uniforms, kMaxSteps * 2 * kBlock, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)) {
            return fail("frame resources");
        }
        for (int i = 0; i < kMaxSteps; ++i) {
            const VkDescriptorSetLayout two[2] = {texture_layout, block_layout};
            VkDescriptorSetAllocateInfo a{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            a.descriptorPool = descriptors, a.descriptorSetCount = 2, a.pSetLayouts = two;
            VkDescriptorSet made[2];
            if (!Check(vkAllocateDescriptorSets(device, &a, made), "descriptor sets")) return fail("descriptor sets");
            f.textures[i] = made[0], f.blocks[i] = made[1];
        }
    }

    // SMAA's two lookup textures, once.
    constexpr VkImageUsageFlags kLookup = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    Buffer staging;
    const VkDeviceSize area_bytes = AREATEX_WIDTH * AREATEX_HEIGHT * 2, at_search = (area_bytes + 15) & ~VkDeviceSize{15};
    if (!MakeImage(area, AREATEX_WIDTH, AREATEX_HEIGHT, VK_FORMAT_R8G8_UNORM, kLookup) ||
        !MakeImage(search, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, VK_FORMAT_R8_UNORM, kLookup) ||
        !MakeBuffer(staging, at_search + SEARCHTEX_WIDTH * SEARCHTEX_HEIGHT, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
        Destroy(staging);
        return fail("SMAA's lookup textures");
    }
    std::memcpy(staging.at, areaTexBytes, area_bytes);
    std::memcpy(static_cast<std::uint8_t*>(staging.at) + at_search, searchTexBytes, SEARCHTEX_WIDTH * SEARCHTEX_HEIGHT);
    Frame* f = Begin();
    if (!f) {
        Destroy(staging);
        return fail("first submission");
    }
    for (const Image* i : {&area, &search}) {
        Barrier(f->commands, i->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy copy{};
        copy.bufferOffset = i == &area ? 0 : at_search;
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {static_cast<std::uint32_t>(i->w), static_cast<std::uint32_t>(i->h), 1};
        vkCmdCopyBufferToImage(f->commands, staging.buffer, i->image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
        Barrier(f->commands, i->image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    }
    const bool sent = Submit(*f) && Check(vkDeviceWaitIdle(device), "vkDeviceWaitIdle");
    Destroy(staging);
    return sent || fail("first submission");
}

// The next frame's resources, its last submission finished and its picture let go.
Frame* ZeroCopy::Impl::Begin() {
    Frame& f = frames[next];
    if (!Check(vkWaitForFences(device, 1, &f.fence, VK_TRUE, 1'000'000'000), "vkWaitForFences")) return nullptr;
    std::uint64_t t[2];
    if (f.timed && vkGetQueryPoolResults(device, queries, next * 2, 2, sizeof t, t, sizeof t[0],
                                         VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
        stats.gpu_ms = static_cast<double>(t[1] - t[0]) * tick_ns / 1e6;
    }
    f.timed = false;
    f.held.reset();
    completed = std::max(completed, f.serial);
    Collect();
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (!Check(vkResetCommandBuffer(f.commands, 0), "reset") || !Check(vkBeginCommandBuffer(f.commands, &begin), "begin")) {
        return nullptr;
    }
    if (queries) {
        vkCmdResetQueryPool(f.commands, queries, next * 2, 2);
        vkCmdWriteTimestamp(f.commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, queries, next * 2);
    }
    return &f;
}

bool ZeroCopy::Impl::Submit(Frame& f) {
    if (queries) vkCmdWriteTimestamp(f.commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, next * 2 + 1);
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1, submit.pCommandBuffers = &f.commands;
    if (!Check(vkEndCommandBuffer(f.commands), "end") || !Check(vkResetFences(device, 1, &f.fence), "reset fence") ||
        !Check(vkQueueSubmit(queue, 1, &submit, f.fence), "vkQueueSubmit")) {
        lost = true;  // (the fence would never signal)
        return false;
    }
    f.timed = queries != VK_NULL_HANDLE;
    f.serial = ++submitted;
    next = (next + 1) % kFrames;
    return true;
}

void ZeroCopy::Impl::Idle() {
    if (!device) return;
    vkDeviceWaitIdle(device);
    for (Frame& f : frames) f.held.reset();
    completed = submitted + 1;  // (nothing is in flight: what waits for a later submission goes too)
    Collect();
}

void ZeroCopy::Impl::DropTarget(Target& t) {
    if (t.texture) {
        if (output == t.texture) output = nullptr;
        SDL_DestroyTexture(t.texture);
        t.texture = nullptr;
    }
    Retire(t);  // (SDL_DestroyTexture has submitted SDL's own draws of it)
}

bool ZeroCopy::Impl::EnsureTarget(int slot, int w, int h) {
    Target& t = targets[slot];
    if (t.image && t.w == w && t.h == h) return true;
    DropTarget(t);
    if (!MakeImage(t, w, h, kFormat,
                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                       VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) {  // (SDL's view of it asks for both transfer usages)
        DropTarget(t);
        return false;
    }
    VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fb.renderPass = pass, fb.attachmentCount = 1, fb.pAttachments = &t.view;
    fb.width = static_cast<std::uint32_t>(w), fb.height = static_cast<std::uint32_t>(h), fb.layers = 1;
    if (!Check(vkCreateFramebuffer(device, &fb, nullptr, &t.framebuffer), "vkCreateFramebuffer")) {
        DropTarget(t);  // (else the next call would take it for a whole one)
        return false;
    }
    ++stats.targets_made;
    return true;
}

Import* ZeroCopy::Impl::ImportOf(const mh4n::present::SharedPicture& picture) {
    const std::uint64_t id = picture.BufferId();
    if (auto it = imports.find(id); it != imports.end()) {
        it->second.used = tick;
        return &it->second;
    }
    const auto* m = static_cast<const mh4n::present::ExternalSharedMemory*>(picture.HardwareBuffer());
    if (m == nullptr || m->fd < 0 || m->width == 0 || m->height == 0 || picture.Target() != nullptr) return nullptr;
    // Opaque fds are only valid on the same device and driver (a laptop with two GPUs): refuse anything else.
    if (std::memcmp(device_uuid, m->device_uuid, 16) != 0 || std::memcmp(driver_uuid, m->driver_uuid, 16) != 0) {
        SDL_Log("zero-copy: the game renders on another GPU or driver than the window's (%s)", name.c_str());
        return nullptr;
    }
    // The image exactly as gpu/backend/shared/shared_images.cpp makes it.
    constexpr VkImageUsageFlags kUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                         VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const VkImageTiling tiling = m->linear ? VK_IMAGE_TILING_LINEAR : VK_IMAGE_TILING_OPTIMAL;
    VkPhysicalDeviceExternalImageFormatInfo external_info{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO, nullptr,
        VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT};
    VkPhysicalDeviceImageFormatInfo2 query{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2, &external_info,
                                           kFormat, VK_IMAGE_TYPE_2D, tiling, kUsage, 0};
    VkExternalImageFormatProperties external_props{VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
    VkImageFormatProperties2 props{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2, &external_props};
    VkFormatProperties format{};
    vkGetPhysicalDeviceFormatProperties(physical, kFormat, &format);
    constexpr VkFormatFeatureFlags kRead = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                                           VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if (vkGetPhysicalDeviceImageFormatProperties2(physical, &query, &props) != VK_SUCCESS ||
        !(external_props.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) ||
        ((m->linear ? format.linearTilingFeatures : format.optimalTilingFeatures) & kRead) != kRead) {
        SDL_Log("zero-copy: the GPU cannot import and sample the renderer's image");
        return nullptr;
    }

    Import im;
    im.used = tick;
    VkExternalMemoryImageCreateInfo external{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, nullptr,
                                             VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT};
    VkImageCreateInfo create{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &external};
    create.imageType = VK_IMAGE_TYPE_2D;
    create.format = kFormat;
    create.extent = {m->width, m->height, 1};
    create.mipLevels = create.arrayLayers = 1;
    create.samples = VK_SAMPLE_COUNT_1_BIT;
    create.tiling = tiling;
    create.usage = kUsage;
    if (!Check(vkCreateImage(device, &create, nullptr, &im.image), "vkCreateImage (import)")) return nullptr;
    VkMemoryRequirements needs{};
    vkGetImageMemoryRequirements(device, im.image, &needs);
    // (an opaque fd is imported with the exporter's memory type: the same choice as the exporter's)
    std::uint32_t type = MemoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == ~0u) type = MemoryType(needs.memoryTypeBits, 0);
    const int fd = needs.size <= m->size && type != ~0u ? dup(m->fd) : -1;
    VkImportMemoryFdInfoKHR import{VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, nullptr,
                                   VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, fd};
    VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, &import, im.image,
                                            VK_NULL_HANDLE};
    VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &dedicated, m->size, type};
    if (fd < 0 || vkAllocateMemory(device, &allocate, nullptr, &im.memory) != VK_SUCCESS) {
        if (fd >= 0) close(fd);  // (Vulkan owns it only after a successful import)
        im.memory = VK_NULL_HANDLE;
        Destroy(im);
        return nullptr;
    }
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = im.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = kFormat;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (!Check(vkBindImageMemory(device, im.image, im.memory, 0), "bind (import)") ||
        !Check(vkCreateImageView(device, &view, nullptr, &im.view), "view (import)")) {
        Destroy(im);
        return nullptr;
    }
    im.w = static_cast<int>(m->width), im.h = static_cast<int>(m->height);
    ++stats.imports;
    // (sizes no longer drawn: the least recently used import goes)
    while (imports.size() >= kMaxImports) {
        auto oldest = imports.begin();
        for (auto it = imports.begin(); it != imports.end(); ++it) {
            if (it->second.used < oldest->second.used) oldest = it;
        }
        Retire(oldest->second);
        imports.erase(oldest);
    }
    return &imports.emplace(id, im).first->second;
}

// Records the input stage (a blit, when a part, another size or no pass at all is wanted) and the passes.
bool ZeroCopy::Impl::Run(Frame& f, const Source& src, int in_w, int in_h, const std::vector<FxStep>& plan,
                         const Settings& settings, int* out_slot) {
    VkImageView current = src.view;
    VkImageLayout current_layout = VK_IMAGE_LAYOUT_GENERAL;
    int cw = src.w, ch = src.h, slot = -1;
    if (plan.empty() || src.x != 0 || src.y != 0 || src.part_w != src.w || src.part_h != src.h || in_w != src.w ||
        in_h != src.h) {
        if (!EnsureTarget(kInput, in_w, in_h)) return false;
        const Target& t = targets[kInput];
        Barrier(f.commands, t.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkImageBlit blit{};
        blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[0] = {src.x, src.y, 0};
        blit.srcOffsets[1] = {src.x + src.part_w, src.y + src.part_h, 1};
        blit.dstOffsets[1] = {in_w, in_h, 1};
        vkCmdBlitImage(f.commands, src.image, VK_IMAGE_LAYOUT_GENERAL, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                       &blit, settings.scaling_filter == "nearest" ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
        Barrier(f.commands, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        current = t.view, current_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        cw = in_w, ch = in_h, slot = kInput;
    }
    int index = 0;
    for (const FxStep& step : plan) {
        if (index >= kMaxSteps || !EnsureTarget(step.slot, step.w, step.h)) return false;
        // texture 0: the picture (SMAA's weights: the edges); 1 and 2: the weights, or the lookup textures
        VkDescriptorImageInfo images[3];
        images[0] = {sampler, current, current_layout};
        int iw = cw, ih = ch;
        images[1] = images[2] = images[0];
        if (step.pass == FxPass::kWeights) {
            images[0] = {sampler, targets[0].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            iw = targets[0].w, ih = targets[0].h;
            images[1] = {sampler, area.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            images[2] = {sampler, search.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        } else if (step.pass == FxPass::kBlend) {
            images[1] = images[2] = {sampler, targets[1].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        }
        float block[16] = {1.0f / iw, 1.0f / ih, static_cast<float>(iw), static_cast<float>(ih),
                           1.0f / step.w, 1.0f / step.h, static_cast<float>(step.w), static_cast<float>(step.h)};
        std::memcpy(block + 8, step.c, sizeof step.c);
        std::memcpy(block + 12, step.d, sizeof step.d);
        const VkDeviceSize at = index * 2 * kBlock;
        auto* bytes = static_cast<std::uint8_t*>(f.uniforms.at);
        std::memcpy(bytes + at, block, sizeof block);
        std::memcpy(bytes + at + kBlock, step.matrix, sizeof step.matrix);
        const VkDescriptorBufferInfo buffers[2] = {{f.uniforms.buffer, at, sizeof block},
                                                   {f.uniforms.buffer, at + kBlock, sizeof step.matrix}};
        VkWriteDescriptorSet writes[2] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
        writes[0].dstSet = f.textures[index], writes[0].descriptorCount = 3;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, writes[0].pImageInfo = images;
        writes[1].dstSet = f.blocks[index], writes[1].descriptorCount = 2;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, writes[1].pBufferInfo = buffers;
        vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);

        const Target& t = targets[step.slot];
        const VkClearValue clear{};
        VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        begin.renderPass = pass, begin.framebuffer = t.framebuffer;
        begin.renderArea.extent = {static_cast<std::uint32_t>(step.w), static_cast<std::uint32_t>(step.h)};
        begin.clearValueCount = 1, begin.pClearValues = &clear;
        vkCmdBeginRenderPass(f.commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(f.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelines[static_cast<int>(step.pass)]);
        const VkDescriptorSet sets[2] = {f.textures[index], f.blocks[index]};
        vkCmdBindDescriptorSets(f.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 2, 2, sets, 0, nullptr);
        const VkViewport viewport{0, 0, static_cast<float>(step.w), static_cast<float>(step.h), 0, 1};
        vkCmdSetViewport(f.commands, 0, 1, &viewport);
        vkCmdSetScissor(f.commands, 0, 1, &begin.renderArea);
        vkCmdDraw(f.commands, 3, 1, 0, 0);
        vkCmdEndRenderPass(f.commands);
        if (FxAdvances(step.pass)) {
            current = t.view, current_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            cw = step.w, ch = step.h, slot = step.slot;
        }
        ++index;
    }
    *out_slot = slot;
    return slot >= 0;
}

SDL_Texture* ZeroCopy::Impl::Wrap(int slot) {
    Target& t = targets[slot];
    if (t.texture) return t.texture;
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_RGBA32);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STATIC);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, t.w);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, t.h);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_VULKAN_TEXTURE_NUMBER,
                          static_cast<Sint64>(reinterpret_cast<std::uintptr_t>(t.image)));
    SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_VULKAN_LAYOUT_NUMBER, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    t.texture = SDL_CreateTextureWithProperties(renderer, props);
    SDL_DestroyProperties(props);
    if (t.texture) SDL_SetTextureBlendMode(t.texture, SDL_BLENDMODE_NONE);
    return t.texture;
}

// ---- the public side ------------------------------------------------------------------------------------------------

ZeroCopy::ZeroCopy() : impl_(std::make_unique<Impl>()) {}
ZeroCopy::~ZeroCopy() { Shutdown(); }
bool ZeroCopy::Ready() const { return impl_->renderer != nullptr; }
bool ZeroCopy::ImportFailed() const { return impl_->import_failed; }
bool ZeroCopy::DeviceLost() const { return impl_->lost; }
std::string ZeroCopy::DeviceName() const { return impl_->name; }
int ZeroCopy::InternalWidth() const { return impl_->internal_w; }
int ZeroCopy::InternalHeight() const { return impl_->internal_h; }
const ZeroCopy::Stats& ZeroCopy::GetStats() const { return impl_->stats; }

SDL_Renderer* ZeroCopy::CreateRenderer(SDL_Window* window, std::string* why) {
    Shutdown();
    Impl& s = *impl_;
    if (!s.MakeDevice(window, why) || !s.MakeObjects(why)) {
        Shutdown();
        return nullptr;
    }
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_RENDERER_CREATE_NAME_STRING, "vulkan");
    SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, window);
    SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_VULKAN_INSTANCE_POINTER, s.instance);
    SDL_SetNumberProperty(props, SDL_PROP_RENDERER_CREATE_VULKAN_SURFACE_NUMBER,
                          static_cast<Sint64>(reinterpret_cast<std::uintptr_t>(s.surface)));
    SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_VULKAN_PHYSICAL_DEVICE_POINTER, s.physical);
    SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_VULKAN_DEVICE_POINTER, s.device);
    SDL_SetNumberProperty(props, SDL_PROP_RENDERER_CREATE_VULKAN_GRAPHICS_QUEUE_FAMILY_INDEX_NUMBER, s.family);
    SDL_SetNumberProperty(props, SDL_PROP_RENDERER_CREATE_VULKAN_PRESENT_QUEUE_FAMILY_INDEX_NUMBER, s.family);
    s.renderer = SDL_CreateRendererWithProperties(props);
    SDL_DestroyProperties(props);
    if (!s.renderer) {
        if (why) *why = SDL_GetError();
        Shutdown();
        return nullptr;
    }
    return s.renderer;
}

SDL_Texture* ZeroCopy::Show(const std::shared_ptr<const mh4n::present::SharedPicture>& picture,
                            const mh4n::present::ImageRegion& region, int dst_w, int dst_h, const Settings& settings) {
    Impl& s = *impl_;
    if (!Ready() || s.lost || s.import_failed || !picture) return nullptr;
    ++s.tick;
    s.ReleaseRead();
    const int part_w = static_cast<int>(region.width), part_h = static_cast<int>(region.height);
    const Resolution in = InternalSize(part_w, part_h, settings, s.max_dim);
    const std::vector<FxStep> plan = PlanFx(in.width, in.height, dst_w, dst_h, settings);
    // What decides the output: the picture, its part, and the passes.
    std::vector<std::uint8_t> key(reinterpret_cast<const std::uint8_t*>(plan.data()),
                                  reinterpret_cast<const std::uint8_t*>(plan.data() + plan.size()));
    for (const int v : {static_cast<int>(region.x), static_cast<int>(region.y), part_w, part_h, in.width, in.height,
                        static_cast<int>(settings.scaling_filter == "nearest")}) {
        const auto* b = reinterpret_cast<const std::uint8_t*>(&v);
        key.insert(key.end(), b, b + sizeof v);
    }
    const bool same = !s.shown_of.owner_before(picture) && !picture.owner_before(s.shown_of);
    if (s.output && same && key == s.shown_key) return s.output;
    if (!picture->WaitReady(s.output && s.misses < kMaxMisses ? kPollNs : kWaitNs)) {
        ++s.misses;
        return s.output;  // (not finished: the last picture again)
    }
    s.misses = 0;
    Import* im = s.ImportOf(*picture);
    if (!im) {
        s.import_failed = true;
        return nullptr;
    }
    if (region.x + region.width > static_cast<unsigned>(im->w) || region.y + region.height > static_cast<unsigned>(im->h)) {
        return s.output;
    }
    const Uint64 from = SDL_GetTicksNS();
    Frame* f = s.Begin();
    if (!f) return nullptr;
    f->held = picture;  // (until this submission has finished: the renderer draws elsewhere meanwhile)
    // From the renderer (VK_QUEUE_FAMILY_EXTERNAL; the image stays GENERAL) and back after the read.
    constexpr VkPipelineStageFlags kReads = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    s.Barrier(f->commands, im->image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, 0,
              VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT, kReads, kReads,
              VK_QUEUE_FAMILY_EXTERNAL, s.family);
    const Source source{im->image, im->view, im->w, im->h, static_cast<int>(region.x), static_cast<int>(region.y),
                        part_w, part_h};
    int slot = -1;
    const bool ran = s.Run(*f, source, in.width, in.height, plan, settings, &slot);
    s.Barrier(f->commands, im->image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, 0, 0, kReads,
              VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s.family, VK_QUEUE_FAMILY_EXTERNAL);
    if (!s.Submit(*f) || !ran) return nullptr;
    s.stats.record_ms = static_cast<double>(SDL_GetTicksNS() - from) / 1e6;
    ++s.stats.shared_frames;
    s.internal_w = in.width, s.internal_h = in.height;
    s.shown_of = picture;
    s.shown_pixels.reset();
    s.shown_key = std::move(key);
    return s.output = s.Wrap(slot);
}

SDL_Texture* ZeroCopy::Show(const std::shared_ptr<const std::vector<std::uint8_t>>& pixels, int w, int h, int dst_w,
                            int dst_h, const Settings& settings) {
    Impl& s = *impl_;
    if (!Ready() || s.lost || !pixels || w <= 0 || h <= 0 || pixels->size() < static_cast<std::size_t>(w) * h * 4) {
        return nullptr;
    }
    ++s.tick;
    const Resolution in = InternalSize(w, h, settings, s.max_dim);
    const std::vector<FxStep> plan = PlanFx(in.width, in.height, dst_w, dst_h, settings);
    std::vector<std::uint8_t> key(reinterpret_cast<const std::uint8_t*>(plan.data()),
                                  reinterpret_cast<const std::uint8_t*>(plan.data() + plan.size()));
    for (const int v : {w, h, in.width, in.height, static_cast<int>(settings.scaling_filter == "nearest")}) {
        const auto* b = reinterpret_cast<const std::uint8_t*>(&v);
        key.insert(key.end(), b, b + sizeof v);
    }
    const bool same = !s.shown_of.owner_before(pixels) && !pixels.owner_before(s.shown_of);
    if (s.output && same && key == s.shown_key) return s.output;

    const Uint64 from = SDL_GetTicksNS();
    if (s.upload.w != w || s.upload.h != h) {
        s.Retire(s.upload);
        if (!s.MakeImage(s.upload, w, h, kFormat,
                         VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
            s.Destroy(s.upload);
            return nullptr;
        }
    }
    Frame* f = s.Begin();
    if (!f) return nullptr;
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(w) * h * 4;
    if (f->staging.size < bytes) {  // (this frame's last submission has finished: Begin)
        s.Destroy(f->staging);
        if (!s.MakeBuffer(f->staging, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) return nullptr;
    }
    std::memcpy(f->staging.at, pixels->data(), bytes);
    s.Barrier(f->commands, s.upload.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0,
              VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
              VK_PIPELINE_STAGE_TRANSFER_BIT);
    s.Upload(f->commands, f->staging, s.upload.image, w, h);
    s.Barrier(f->commands, s.upload.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
              VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT,
              VK_PIPELINE_STAGE_TRANSFER_BIT,
              VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    const Source source{s.upload.image, s.upload.view, w, h, 0, 0, w, h};
    int slot = -1;
    const bool ran = s.Run(*f, source, in.width, in.height, plan, settings, &slot);
    if (!s.Submit(*f) || !ran) return nullptr;
    s.stats.record_ms = static_cast<double>(SDL_GetTicksNS() - from) / 1e6;
    ++s.stats.uploaded_frames;
    s.internal_w = in.width, s.internal_h = in.height;
    s.shown_of = pixels;
    s.shown_pixels = pixels;
    s.shown_key = std::move(key);
    return s.output = s.Wrap(slot);
}

void ZeroCopy::ReleaseTargets() {
    Impl& s = *impl_;
    if (!s.device || (s.imports.empty() && !s.output && !s.upload.image)) return;
    SDL_FlushRenderer(s.renderer);
    for (Target& t : s.targets) s.DropTarget(t);
    for (auto& [id, import] : s.imports) s.Retire(import);
    s.imports.clear();
    s.Retire(s.upload);
    s.Idle();  // (after the textures: SDL submits as it destroys them)
    s.misses = 0;
    s.output = nullptr;
    s.shown_of.reset();
    s.shown_pixels.reset();
    s.shown_key.clear();
    s.import_failed = false;  // (the next game may render on another GPU)
}

void ZeroCopy::Shutdown() {
    Impl& s = *impl_;
    if (s.device && s.vkDeviceWaitIdle) {
        // (the renderer is gone: its textures with it)
        for (Target& t : s.targets) t.texture = nullptr;
        s.Idle();
        for (Target& t : s.targets) s.Destroy(static_cast<Image&>(t));
        for (auto& [id, import] : s.imports) s.Destroy(import);
        s.imports.clear();
        for (Image* i : {&s.upload, &s.area, &s.search}) s.Destroy(*i);
        for (Frame& f : s.frames) {
            s.Destroy(f.uniforms);
            s.Destroy(f.staging);
            if (f.fence) s.vkDestroyFence(s.device, f.fence, nullptr);
        }
        if (s.queries) s.vkDestroyQueryPool(s.device, s.queries, nullptr);
        if (s.commands) s.vkDestroyCommandPool(s.device, s.commands, nullptr);
        if (s.descriptors) s.vkDestroyDescriptorPool(s.device, s.descriptors, nullptr);
        for (VkPipeline p : s.pipelines) {
            if (p) s.vkDestroyPipeline(s.device, p, nullptr);
        }
        if (s.layout) s.vkDestroyPipelineLayout(s.device, s.layout, nullptr);
        for (VkDescriptorSetLayout l : {s.empty_layout, s.texture_layout, s.block_layout}) {
            if (l) s.vkDestroyDescriptorSetLayout(s.device, l, nullptr);
        }
        if (s.sampler) s.vkDestroySampler(s.device, s.sampler, nullptr);
        if (s.pass) s.vkDestroyRenderPass(s.device, s.pass, nullptr);
    }
    if (s.device && s.vkDestroyDevice) s.vkDestroyDevice(s.device, nullptr);
    if (s.surface) SDL_Vulkan_DestroySurface(s.instance, s.surface, nullptr);
    if (s.instance && s.vkDestroyInstance) s.vkDestroyInstance(s.instance, nullptr);
    if (s.library) SDL_Vulkan_UnloadLibrary();
    impl_ = std::make_unique<Impl>();
}

}  // namespace linux_port
