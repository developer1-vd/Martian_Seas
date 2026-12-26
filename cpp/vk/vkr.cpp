#include "vkr.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "raymath.h"

// SPIR-V, compiled from shaders/ at build time
#include "batch_frag.h"
#include "batch_vert.h"
#include "depth_vert.h"
#include "down_frag.h"
#include "lit_frag.h"
#include "mesh_vert.h"
#include "planet_frag.h"
#include "post_frag.h"
#include "reflect_frag.h"
#include "quad_vert.h"
#include "sky_frag.h"
#include "up_frag.h"

namespace vkr {
namespace {

#define VK_CHECK(x)                                                                    \
    do {                                                                               \
        VkResult r_ = (x);                                                             \
        if (r_ < 0) {                                                                  \
            std::fprintf(stderr, "Vulkan error %d at %s:%d: %s\n", r_, __FILE__, __LINE__, #x); \
            std::abort();                                                              \
        }                                                                              \
    } while (0)

constexpr int kFrames = 2;
constexpr VkDeviceSize kRingSize = 16u << 20;
constexpr VkFormat kHdr = VK_FORMAT_R16G16B16A16_SFLOAT, kDepth = VK_FORMAT_D32_SFLOAT;

struct Tex {
    bool live = false;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkFormat format = VK_FORMAT_UNDEFINED;
    int w = 0, h = 0, levels = 1;
    bool isDepth = false, target = false, mipsOn = false;
    int filter = TEXTURE_FILTER_POINT, wrap = TEXTURE_WRAP_REPEAT;
    // depth attachment of a colour target
    VkImage dimage = VK_NULL_HANDLE;
    VkDeviceMemory dmem = VK_NULL_HANDLE;
    VkImageView dview = VK_NULL_HANDLE;
    VkImageLayout dlayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkDescriptorSet set = VK_NULL_HANDLE;
};

struct MeshRec {
    bool live = false;
    VkBuffer vb = VK_NULL_HANDLE, ib = VK_NULL_HANDLE;
    VkDeviceMemory vm = VK_NULL_HANDLE, im = VK_NULL_HANDLE;
    uint32_t vertexCount = 0, indexCount = 0;
};

struct Frame {
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkSemaphore acquired = VK_NULL_HANDLE;
    VkBuffer ring = VK_NULL_HANDLE;
    VkDeviceMemory ringMem = VK_NULL_HANDLE;
    uint8_t* ringPtr = nullptr;
    VkDeviceSize ringOff = 0;
    VkDescriptorSet uboSet = VK_NULL_HANDLE;
};

struct MeshVtx {
    float pos[3], uv[2], n[3];
    unsigned char c[4];
};
static_assert(sizeof(MeshVtx) == 36, "mesh vertex layout");
static_assert(sizeof(Vtx) == 24, "batch vertex layout");
static_assert(sizeof(Push) == 128, "push constants");

struct State {
    GLFWwindow* win = nullptr;
    bool vsync = true;
    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice gpu = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props{};
    VkPhysicalDeviceMemoryProperties memProps{};
    bool anisotropy = false;
    VkDevice device = VK_NULL_HANDLE;
    uint32_t queueFamily = 0;
    VkQueue queue = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE, oncePool = VK_NULL_HANDLE;

    // swapchain
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat swapFormat = VK_FORMAT_B8G8R8A8_UNORM;
    VkExtent2D swapExtent{};
    std::vector<VkImage> swapImages;
    std::vector<VkImageView> swapViews;
    std::vector<VkImageLayout> swapLayouts;
    std::vector<VkSemaphore> renderDone;
    bool swapDirty = false;

    Frame frames[kFrames];
    int fi = 0;                 // frame slot
    uint64_t frameNumber = 0;   // frames submitted so far
    bool frameOpen = false;
    bool acquired = false;
    bool screenSkip = false;    // could not get a window image this frame
    uint32_t imageIndex = 0;

    // resources
    std::vector<Tex> texs;
    std::vector<MeshRec> meshes;
    std::vector<std::pair<uint64_t, std::function<void()>>> graveyard;
    std::map<int, VkSampler> samplers;
    std::vector<VkDescriptorPool> pools;
    VkDescriptorSetLayout uboLayout = VK_NULL_HANDLE, texLayout = VK_NULL_HANDLE, auxLayout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    std::map<uint64_t, VkPipeline> pipelines;
    std::map<std::pair<int, int>, VkDescriptorSet> auxSets;
    VkShaderModule modules[16]{};
    int whiteTex = 0;

    // drawing state
    Globals g{};
    bool gDirty = true;
    VkDeviceSize uboOff = 0;
    int screenW = 1, screenH = 1;
    int cur = 0;           // target asked for
    int active = -1;       // target being rendered (-1 none)
    bool in3D = false;
    int blend = BLEND_ALPHA;
    bool cull = true, depthWrite = true;
    bool scissorOn = false;
    int sx = 0, sy = 0, sw = 0, sh = 0;
    int aux0 = 0, aux1 = 0;
    // what is bound in the command buffer
    VkPipeline boundPipe = VK_NULL_HANDLE;
    VkDescriptorSet boundTex = VK_NULL_HANDLE, boundAux = VK_NULL_HANDLE;
    VkDeviceSize boundUbo = ~VkDeviceSize(0);
    int dynCull = -1, dynTest = -1, dynWrite = -1;
    // batch
    std::vector<Vtx> batch;
    int batchTex = 0;
};
State S;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
uint32_t findMemory(uint32_t bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < S.memProps.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (S.memProps.memoryTypes[i].propertyFlags & want) == want) return i;
    std::fprintf(stderr, "Vulkan: no suitable memory type\n");
    std::abort();
}

void makeBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props, VkBuffer& buf, VkDeviceMemory& mem) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VK_CHECK(vkCreateBuffer(S.device, &bi, nullptr, &buf));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(S.device, buf, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = findMemory(req.memoryTypeBits, props);
    VK_CHECK(vkAllocateMemory(S.device, &ai, nullptr, &mem));
    VK_CHECK(vkBindBufferMemory(S.device, buf, mem, 0));
}

void makeImage(int w, int h, int levels, VkFormat fmt, VkImageUsageFlags usage, VkImage& img, VkDeviceMemory& mem) {
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = fmt;
    ii.extent = {uint32_t(w), uint32_t(h), 1};
    ii.mipLevels = uint32_t(levels);
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = usage;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VK_CHECK(vkCreateImage(S.device, &ii, nullptr, &img));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(S.device, img, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = findMemory(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VK_CHECK(vkAllocateMemory(S.device, &ai, nullptr, &mem));
    VK_CHECK(vkBindImageMemory(S.device, img, mem, 0));
}

VkImageView makeView(VkImage img, VkFormat fmt, VkImageAspectFlags aspect, int levels) {
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange = {aspect, 0, uint32_t(levels), 0, 1};
    VkImageView v;
    VK_CHECK(vkCreateImageView(S.device, &vi, nullptr, &v));
    return v;
}

// One barrier for one image: everything before, everything after. Simple and
// plenty fast for the handful of target switches in a frame.
void transition(VkCommandBuffer cmd, VkImage img, VkImageAspectFlags aspect, VkImageLayout from, VkImageLayout to, int baseLevel = 0,
                int levels = VK_REMAINING_MIP_LEVELS) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = {aspect, uint32_t(baseLevel), uint32_t(levels), 0, 1};
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.imageMemoryBarrierCount = 1;
    d.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &d);
}

VkCommandBuffer beginOnce() {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = S.oncePool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd;
    VK_CHECK(vkAllocateCommandBuffers(S.device, &ai, &cmd));
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(cmd, &bi));
    return cmd;
}

void endOnce(VkCommandBuffer cmd) {
    VK_CHECK(vkEndCommandBuffer(cmd));
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    VK_CHECK(vkQueueSubmit(S.queue, 1, &si, VK_NULL_HANDLE));
    VK_CHECK(vkQueueWaitIdle(S.queue));
    vkFreeCommandBuffers(S.device, S.oncePool, 1, &cmd);
}

// Free something once no frame in flight can still use it.
void later(std::function<void()> f) { S.graveyard.push_back({S.frameNumber, std::move(f)}); }

void buryDue(bool all) {
    size_t keep = 0;
    for (size_t i = 0; i < S.graveyard.size(); ++i) {
        if (all || S.graveyard[i].first + kFrames <= S.frameNumber) S.graveyard[i].second();
        else S.graveyard[keep++] = std::move(S.graveyard[i]);
    }
    S.graveyard.resize(keep);
}

VkDescriptorSet allocSet(VkDescriptorSetLayout layout) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!S.pools.empty()) {
            VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ai.descriptorPool = S.pools.back();
            ai.descriptorSetCount = 1;
            ai.pSetLayouts = &layout;
            VkDescriptorSet set;
            if (vkAllocateDescriptorSets(S.device, &ai, &set) == VK_SUCCESS) return set;
        }
        VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4096}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 16}};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        pi.maxSets = 2048;
        pi.poolSizeCount = 2;
        pi.pPoolSizes = sizes;
        VkDescriptorPool p;
        VK_CHECK(vkCreateDescriptorPool(S.device, &pi, nullptr, &p));
        S.pools.push_back(p);
    }
    std::fprintf(stderr, "Vulkan: out of descriptor sets\n");
    std::abort();
}

void freeSet(VkDescriptorSet set) {
    if (!set) return;
    // which pool it came from does not matter to drivers in practice, but be exact
    later([set] {
        for (VkDescriptorPool p : S.pools)
            if (vkFreeDescriptorSets(S.device, p, 1, &set) == VK_SUCCESS) return;
    });
}

VkSampler sampler(int filter, int wrap, bool mips, bool depth) {
    if (depth) filter = TEXTURE_FILTER_POINT;
    if (!mips && filter >= TEXTURE_FILTER_TRILINEAR) filter = TEXTURE_FILTER_BILINEAR;
    int key = filter * 64 + wrap * 4 + (mips ? 2 : 0) + (depth ? 1 : 0);
    auto it = S.samplers.find(key);
    if (it != S.samplers.end()) return it->second;
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    bool linear = filter != TEXTURE_FILTER_POINT;
    si.magFilter = si.minFilter = linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    si.mipmapMode = filter >= TEXTURE_FILTER_TRILINEAR ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    VkSamplerAddressMode am = wrap == TEXTURE_WRAP_CLAMP ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
                              : wrap == TEXTURE_WRAP_MIRROR_REPEAT ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT
                              : wrap == TEXTURE_WRAP_MIRROR_CLAMP ? VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE
                                                                  : VK_SAMPLER_ADDRESS_MODE_REPEAT;
    si.addressModeU = si.addressModeV = si.addressModeW = am;
    si.minLod = 0;
    si.maxLod = mips ? VK_LOD_CLAMP_NONE : 0.0f;
    if (filter >= TEXTURE_FILTER_ANISOTROPIC_4X && S.anisotropy) {
        float want = filter == TEXTURE_FILTER_ANISOTROPIC_4X ? 4.0f : filter == TEXTURE_FILTER_ANISOTROPIC_8X ? 8.0f : 16.0f;
        si.anisotropyEnable = VK_TRUE;
        si.maxAnisotropy = std::min(want, S.props.limits.maxSamplerAnisotropy);
    }
    VkSampler s;
    VK_CHECK(vkCreateSampler(S.device, &si, nullptr, &s));
    S.samplers[key] = s;
    return s;
}

void writeImage(VkDescriptorSet set, uint32_t binding, const Tex& t) {
    VkDescriptorImageInfo ii{};
    ii.sampler = sampler(t.filter, t.wrap, t.mipsOn && t.levels > 1, t.isDepth);
    ii.imageView = t.view;
    ii.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = set;
    w.dstBinding = binding;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(S.device, 1, &w, 0, nullptr);
}

const Tex& tex(int id) {
    if (id > 0 && id < int(S.texs.size()) && S.texs[size_t(id)].live) return S.texs[size_t(id)];
    return S.texs[size_t(S.whiteTex)];
}

// The texture's descriptor set, made when first needed and again after its sampler changes.
VkDescriptorSet texSet(int id) {
    Tex& t = const_cast<Tex&>(tex(id));
    if (!t.set) {
        t.set = allocSet(S.texLayout);
        writeImage(t.set, 0, t);
    }
    return t.set;
}

void forgetSets(int id) {
    Tex& t = S.texs[size_t(id)];
    freeSet(t.set);
    t.set = VK_NULL_HANDLE;
    for (auto it = S.auxSets.begin(); it != S.auxSets.end();) {
        if (it->first.first == id || it->first.second == id) {
            freeSet(it->second);
            it = S.auxSets.erase(it);
        } else {
            ++it;
        }
    }
}

VkDescriptorSet auxSet(int a0, int a1) {
    if (a0 <= 0 || !tex(a0).live) a0 = S.whiteTex;
    if (a1 <= 0 || !tex(a1).live) a1 = S.whiteTex;
    auto key = std::make_pair(a0, a1);
    auto it = S.auxSets.find(key);
    if (it != S.auxSets.end()) return it->second;
    VkDescriptorSet set = allocSet(S.auxLayout);
    writeImage(set, 0, tex(a0));
    writeImage(set, 1, tex(a1));
    S.auxSets[key] = set;
    return set;
}

// ---------------------------------------------------------------------------
// Instance, device, swapchain
// ---------------------------------------------------------------------------
VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT,
                                             const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    if (sev >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) std::fprintf(stderr, "[vulkan] %s\n", data->pMessage);
    return VK_FALSE;
}

bool hasExtension(const std::vector<VkExtensionProperties>& list, const char* name) {
    for (auto& e : list)
        if (std::strcmp(e.extensionName, name) == 0) return true;
    return false;
}

void destroySwapchain() {
    for (VkImageView v : S.swapViews) vkDestroyImageView(S.device, v, nullptr);
    for (VkSemaphore s : S.renderDone) vkDestroySemaphore(S.device, s, nullptr);
    S.swapViews.clear();
    S.renderDone.clear();
}

bool makeSwapchain() {
    VkSurfaceCapabilitiesKHR caps;
    VK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(S.gpu, S.surface, &caps));
    int fw = 0, fh = 0;
    glfwGetFramebufferSize(S.win, &fw, &fh);
    VkExtent2D ext = caps.currentExtent;
    if (ext.width == 0xFFFFFFFFu) {
        ext.width = uint32_t(std::clamp(fw, int(caps.minImageExtent.width), int(caps.maxImageExtent.width)));
        ext.height = uint32_t(std::clamp(fh, int(caps.minImageExtent.height), int(caps.maxImageExtent.height)));
    }
    if (ext.width == 0 || ext.height == 0) return false;  // minimised

    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(S.gpu, S.surface, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(S.gpu, S.surface, &n, formats.data());
    VkSurfaceFormatKHR fmt = formats[0];
    for (auto& f : formats)  // the post shader writes gamma-encoded values itself: use a UNORM image
        if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            fmt = f;
            break;
        }

    vkGetPhysicalDeviceSurfacePresentModesKHR(S.gpu, S.surface, &n, nullptr);
    std::vector<VkPresentModeKHR> modes(n);
    vkGetPhysicalDeviceSurfacePresentModesKHR(S.gpu, S.surface, &n, modes.data());
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (!S.vsync) {
        for (auto m : modes)
            if (m == VK_PRESENT_MODE_MAILBOX_KHR) mode = m;
        if (mode == VK_PRESENT_MODE_FIFO_KHR)
            for (auto m : modes)
                if (m == VK_PRESENT_MODE_IMMEDIATE_KHR) mode = m;
    }

    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = S.surface;
    ci.minImageCount = caps.minImageCount + 1;
    if (caps.maxImageCount && ci.minImageCount > caps.maxImageCount) ci.minImageCount = caps.maxImageCount;
    ci.imageFormat = fmt.format;
    ci.imageColorSpace = fmt.colorSpace;
    ci.imageExtent = ext;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
    ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    for (VkCompositeAlphaFlagBitsKHR a : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                                          VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR})
        if (caps.supportedCompositeAlpha & a) {
            ci.compositeAlpha = a;
            break;
        }
    ci.presentMode = mode;
    ci.clipped = VK_TRUE;
    VkSwapchainKHR old = S.swapchain;
    ci.oldSwapchain = old;
    VK_CHECK(vkCreateSwapchainKHR(S.device, &ci, nullptr, &S.swapchain));
    if (old) {
        destroySwapchain();
        vkDestroySwapchainKHR(S.device, old, nullptr);
    }
    S.swapFormat = fmt.format;
    S.swapExtent = ext;
    vkGetSwapchainImagesKHR(S.device, S.swapchain, &n, nullptr);
    S.swapImages.resize(n);
    vkGetSwapchainImagesKHR(S.device, S.swapchain, &n, S.swapImages.data());
    S.swapLayouts.assign(n, VK_IMAGE_LAYOUT_UNDEFINED);
    for (VkImage img : S.swapImages) {
        S.swapViews.push_back(makeView(img, fmt.format, VK_IMAGE_ASPECT_COLOR_BIT, 1));
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore s;
        VK_CHECK(vkCreateSemaphore(S.device, &si, nullptr, &s));
        S.renderDone.push_back(s);
    }
    S.swapDirty = false;
    return true;
}

// ---------------------------------------------------------------------------
// Pipelines
// ---------------------------------------------------------------------------
VkShaderModule module(const uint32_t* code, size_t bytes) {
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = bytes;
    ci.pCode = code;
    VkShaderModule m;
    VK_CHECK(vkCreateShaderModule(S.device, &ci, nullptr, &m));
    return m;
}

enum { M_MESH_V, M_DEPTH_V, M_BATCH_V, M_QUAD_V, M_BATCH_F, M_LIT_F, M_SKY_F, M_PLANET_F, M_DOWN_F, M_UP_F, M_POST_F, M_REFLECT_F };

void makeModules() {
#define MOD(i, arr) S.modules[i] = module(arr, sizeof(arr))
    MOD(M_MESH_V, spv_mesh_vert);
    MOD(M_DEPTH_V, spv_depth_vert);
    MOD(M_BATCH_V, spv_batch_vert);
    MOD(M_QUAD_V, spv_quad_vert);
    MOD(M_BATCH_F, spv_batch_frag);
    MOD(M_LIT_F, spv_lit_frag);
    MOD(M_SKY_F, spv_sky_frag);
    MOD(M_PLANET_F, spv_planet_frag);
    MOD(M_DOWN_F, spv_down_frag);
    MOD(M_UP_F, spv_up_frag);
    MOD(M_POST_F, spv_post_frag);
    MOD(M_REFLECT_F, spv_reflect_frag);
#undef MOD
}

VkPipelineColorBlendAttachmentState blendState(int mode) {
    VkPipelineColorBlendAttachmentState b{};
    b.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    if (mode == BLEND_NONE) return b;
    b.blendEnable = VK_TRUE;
    b.colorBlendOp = b.alphaBlendOp = VK_BLEND_OP_ADD;
    VkBlendFactor s = VK_BLEND_FACTOR_SRC_ALPHA, d = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    switch (mode) {
        case BLEND_ADDITIVE: s = VK_BLEND_FACTOR_SRC_ALPHA; d = VK_BLEND_FACTOR_ONE; break;
        case BLEND_MULTIPLIED: s = VK_BLEND_FACTOR_DST_COLOR; d = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; break;
        case BLEND_ADD_COLORS: s = VK_BLEND_FACTOR_ONE; d = VK_BLEND_FACTOR_ONE; break;
        case BLEND_SUBTRACT_COLORS:
            s = d = VK_BLEND_FACTOR_ONE;
            b.colorBlendOp = b.alphaBlendOp = VK_BLEND_OP_SUBTRACT;
            break;
        case BLEND_ALPHA_PREMULTIPLY: s = VK_BLEND_FACTOR_ONE; d = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; break;
        default: break;
    }
    b.srcColorBlendFactor = b.srcAlphaBlendFactor = s;
    b.dstColorBlendFactor = b.dstAlphaBlendFactor = d;
    return b;
}

VkPipeline pipeline(int prog, int blend, VkFormat color, VkFormat depth) {
    uint64_t key = uint64_t(prog) | uint64_t(blend) << 8 | uint64_t(color) << 16 | uint64_t(depth) << 40;
    auto it = S.pipelines.find(key);
    if (it != S.pipelines.end()) return it->second;

    int vs = M_MESH_V, fs = -1;
    switch (prog) {
        case PROG_BATCH: vs = M_BATCH_V; fs = M_BATCH_F; break;
        case PROG_LIT: fs = M_LIT_F; break;
        case PROG_SKY: fs = M_SKY_F; break;
        case PROG_PLANET: fs = M_PLANET_F; break;
        case PROG_DEPTH: vs = M_DEPTH_V; break;
        case PROG_DOWN: vs = M_QUAD_V; fs = M_DOWN_F; break;
        case PROG_UP: vs = M_QUAD_V; fs = M_UP_F; break;
        case PROG_POST: vs = M_QUAD_V; fs = M_POST_F; break;
        case PROG_REFLECT: fs = M_REFLECT_F; break;
        default: break;
    }
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, S.modules[vs], "main", nullptr};
    if (fs >= 0) stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, S.modules[fs], "main", nullptr};

    VkVertexInputBindingDescription bind{0, 0, VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attrs[4];
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    if (prog == PROG_BATCH) {
        bind.stride = sizeof(Vtx);
        attrs[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vtx, x)};
        attrs[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vtx, u)};
        attrs[2] = {3, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(Vtx, c)};
        vin.vertexAttributeDescriptionCount = 3;
    } else if (vs == M_MESH_V || vs == M_DEPTH_V) {
        bind.stride = sizeof(MeshVtx);
        attrs[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(MeshVtx, pos)};
        attrs[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(MeshVtx, uv)};
        attrs[2] = {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(MeshVtx, n)};
        attrs[3] = {3, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(MeshVtx, c)};
        vin.vertexAttributeDescriptionCount = vs == M_DEPTH_V ? 1 : 4;
    }
    if (vin.vertexAttributeDescriptionCount) {
        vin.vertexBindingDescriptionCount = 1;
        vin.pVertexBindingDescriptions = &bind;
        vin.pVertexAttributeDescriptions = attrs;
    }
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_BACK_BIT;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState ba = blendState(blend);
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = color != VK_FORMAT_UNDEFINED ? 1 : 0;
    cb.pAttachments = &ba;
    VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
                            VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 5;
    dy.pDynamicStates = dyn;
    VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    ri.colorAttachmentCount = cb.attachmentCount;
    ri.pColorAttachmentFormats = &color;
    ri.depthAttachmentFormat = depth;

    VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pi.pNext = &ri;
    pi.stageCount = fs >= 0 ? 2 : 1;
    pi.pStages = stages;
    pi.pVertexInputState = &vin;
    pi.pInputAssemblyState = &ia;
    pi.pViewportState = &vp;
    pi.pRasterizationState = &rs;
    pi.pMultisampleState = &ms;
    pi.pDepthStencilState = &ds;
    pi.pColorBlendState = &cb;
    pi.pDynamicState = &dy;
    pi.layout = S.layout;
    VkPipeline p;
    VK_CHECK(vkCreateGraphicsPipelines(S.device, VK_NULL_HANDLE, 1, &pi, nullptr, &p));
    S.pipelines[key] = p;
    return p;
}

// ---------------------------------------------------------------------------
// Frames and targets
// ---------------------------------------------------------------------------
Frame& F() { return S.frames[S.fi]; }

void resetBindings() {
    S.boundPipe = VK_NULL_HANDLE;
    S.boundTex = S.boundAux = VK_NULL_HANDLE;
    S.boundUbo = ~VkDeviceSize(0);
    S.dynCull = S.dynTest = S.dynWrite = -1;
}

void ensureFrame() {
    if (S.frameOpen) return;
    Frame& f = F();
    VK_CHECK(vkWaitForFences(S.device, 1, &f.fence, VK_TRUE, UINT64_MAX));
    VK_CHECK(vkResetFences(S.device, 1, &f.fence));
    buryDue(false);
    f.ringOff = 0;
    VK_CHECK(vkResetCommandBuffer(f.cmd, 0));
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(f.cmd, &bi));
    S.frameOpen = true;
    S.acquired = false;
    S.screenSkip = false;
    S.active = -1;
    S.gDirty = true;
    resetBindings();
}

VkDeviceSize ringAlloc(VkDeviceSize bytes, VkDeviceSize align, bool& ok) {
    Frame& f = F();
    VkDeviceSize off = (f.ringOff + align - 1) / align * align;
    ok = off + bytes <= kRingSize;
    if (!ok) {
        static bool told = false;
        if (!told) std::fprintf(stderr, "Vulkan: per-frame buffer full, some drawing skipped\n");
        told = true;
        return 0;
    }
    f.ringOff = off + bytes;
    return off;
}

bool acquire() {
    if (S.acquired) return true;
    if (S.screenSkip) return false;
    for (int tries = 0; tries < 3; ++tries) {
        if (S.swapDirty || !S.swapchain) {
            // Must not hold the frame's command buffer on images we are about to drop: the swapchain
            // images are only touched after this, so recreating here is safe.
            vkDeviceWaitIdle(S.device);
            if (!makeSwapchain()) break;
        }
        VkResult r = vkAcquireNextImageKHR(S.device, S.swapchain, UINT64_MAX, F().acquired, VK_NULL_HANDLE, &S.imageIndex);
        if (r == VK_ERROR_OUT_OF_DATE_KHR) {
            S.swapDirty = true;
            continue;
        }
        if (r == VK_SUBOPTIMAL_KHR) S.swapDirty = true;  // use it, rebuild next frame
        else VK_CHECK(r);
        S.acquired = true;
        return true;
    }
    S.screenSkip = true;
    return false;
}

void endActive() {
    if (S.active < 0) return;
    VkCommandBuffer cmd = F().cmd;
    vkCmdEndRendering(cmd);
    if (S.active > 0) {
        Tex& t = S.texs[size_t(S.active)];
        transition(cmd, t.image, t.isDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, t.layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        t.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    S.active = -1;
}

void applyViewportScissor() {
    VkCommandBuffer cmd = F().cmd;
    int w = targetWidth(), h = targetHeight();
    int fw = w, fh = h;
    if (S.active == 0) {
        fw = int(S.swapExtent.width);
        fh = int(S.swapExtent.height);
    }
    VkViewport vp{0, float(fh), float(fw), -float(fh), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    VkRect2D sc{{0, 0}, {uint32_t(fw), uint32_t(fh)}};
    if (S.scissorOn) {
        float kx = float(fw) / std::max(1, w), ky = float(fh) / std::max(1, h);
        int x0 = std::clamp(int(std::floor(S.sx * kx)), 0, fw), y0 = std::clamp(int(std::floor(S.sy * ky)), 0, fh);
        int x1 = std::clamp(int(std::ceil((S.sx + S.sw) * kx)), 0, fw), y1 = std::clamp(int(std::ceil((S.sy + S.sh) * ky)), 0, fh);
        sc = {{x0, y0}, {uint32_t(std::max(0, x1 - x0)), uint32_t(std::max(0, y1 - y0))}};
    }
    vkCmdSetScissor(cmd, 0, 1, &sc);
}

// Make the wanted target the one being rendered. False when it cannot be (no window image).
bool ensureRendering() {
    ensureFrame();
    if (S.active == S.cur) return true;
    endActive();
    VkCommandBuffer cmd = F().cmd;
    VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}, da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.layerCount = 1;
    if (S.cur == 0) {
        if (!acquire()) return false;
        VkImageLayout& lay = S.swapLayouts[S.imageIndex];
        bool first = lay != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        transition(cmd, S.swapImages[S.imageIndex], VK_IMAGE_ASPECT_COLOR_BIT, first ? VK_IMAGE_LAYOUT_UNDEFINED : lay,
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        lay = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ca.imageView = S.swapViews[S.imageIndex];
        ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ca.loadOp = first ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        ca.clearValue.color = {{0, 0, 0, 1}};
        ri.renderArea.extent = S.swapExtent;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &ca;
    } else {
        Tex& t = S.texs[size_t(S.cur)];
        ri.renderArea.extent = {uint32_t(t.w), uint32_t(t.h)};
        if (t.isDepth) {
            transition(cmd, t.image, VK_IMAGE_ASPECT_DEPTH_BIT, t.layout, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
            t.layout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
            da.imageView = t.view;
        } else {
            transition(cmd, t.image, VK_IMAGE_ASPECT_COLOR_BIT, t.layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            t.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            ca.imageView = t.view;
            ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            ca.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            ri.colorAttachmentCount = 1;
            ri.pColorAttachments = &ca;
            if (t.dimage) {
                if (t.dlayout != VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL) {
                    transition(cmd, t.dimage, VK_IMAGE_ASPECT_DEPTH_BIT, t.dlayout, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
                    t.dlayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
                }
                da.imageView = t.dview;
            }
        }
        if (da.imageView) {
            da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
            da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            ri.pDepthAttachment = &da;
        }
    }
    vkCmdBeginRendering(cmd, &ri);
    S.active = S.cur;
    S.dynCull = S.dynTest = S.dynWrite = -1;
    applyViewportScissor();
    return true;
}

VkFormat activeColor() {
    if (S.active == 0) return S.swapFormat;
    const Tex& t = S.texs[size_t(S.active)];
    return t.isDepth ? VK_FORMAT_UNDEFINED : t.format;
}
VkFormat activeDepth() {
    if (S.active <= 0) return VK_FORMAT_UNDEFINED;
    const Tex& t = S.texs[size_t(S.active)];
    return (t.isDepth || t.dimage) ? kDepth : VK_FORMAT_UNDEFINED;
}

void bindPipe(VkPipeline p) {
    if (p == S.boundPipe) return;
    vkCmdBindPipeline(F().cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    S.boundPipe = p;
}

bool bindGlobals() {
    Frame& f = F();
    if (S.gDirty) {
        bool ok;
        VkDeviceSize align = std::max<VkDeviceSize>(16, S.props.limits.minUniformBufferOffsetAlignment);
        VkDeviceSize off = ringAlloc(sizeof(Globals), align, ok);
        if (!ok) return false;
        std::memcpy(f.ringPtr + off, &S.g, sizeof(Globals));
        S.uboOff = off;
        S.gDirty = false;
    }
    if (S.boundUbo != S.uboOff) {
        uint32_t dyn = uint32_t(S.uboOff);
        vkCmdBindDescriptorSets(f.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, S.layout, 0, 1, &f.uboSet, 1, &dyn);
        S.boundUbo = S.uboOff;
    }
    return true;
}

void bindTex(int id) {
    VkDescriptorSet s = texSet(id);
    if (s == S.boundTex) return;
    vkCmdBindDescriptorSets(F().cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, S.layout, 1, 1, &s, 0, nullptr);
    S.boundTex = s;
}

void bindAux(int a0, int a1) {
    VkDescriptorSet s = auxSet(a0, a1);
    if (s == S.boundAux) return;
    vkCmdBindDescriptorSets(F().cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, S.layout, 2, 1, &s, 0, nullptr);
    S.boundAux = s;
}

void dynState(bool cull, bool test, bool write) {
    VkCommandBuffer cmd = F().cmd;
    if (S.dynCull != int(cull)) vkCmdSetCullMode(cmd, cull ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE), S.dynCull = int(cull);
    if (S.dynTest != int(test)) vkCmdSetDepthTestEnable(cmd, test), S.dynTest = int(test);
    if (S.dynWrite != int(write)) vkCmdSetDepthWriteEnable(cmd, write), S.dynWrite = int(write);
}

void setVP(const Matrix& glViewProj) {
    // OpenGL clip space to Vulkan's: depth from -1..1 to 0..1 (y is handled by the flipped viewport)
    Matrix fix = MatrixIdentity();
    fix.m10 = 0.5f;
    fix.m14 = 0.5f;
    float16 v = MatrixToFloatV(MatrixMultiply(glViewProj, fix));
    std::memcpy(S.g.viewProj, v.v, sizeof(S.g.viewProj));
    S.gDirty = true;
}

void destroyTex(Tex t) {
    if (t.view) vkDestroyImageView(S.device, t.view, nullptr);
    if (t.image) vkDestroyImage(S.device, t.image, nullptr);
    if (t.mem) vkFreeMemory(S.device, t.mem, nullptr);
    if (t.dview) vkDestroyImageView(S.device, t.dview, nullptr);
    if (t.dimage) vkDestroyImage(S.device, t.dimage, nullptr);
    if (t.dmem) vkFreeMemory(S.device, t.dmem, nullptr);
}

int newTexSlot() {
    for (size_t i = 1; i < S.texs.size(); ++i)
        if (!S.texs[i].live) return int(i);
    S.texs.emplace_back();
    return int(S.texs.size() - 1);
}

}  // namespace

// ---------------------------------------------------------------------------
// Public
// ---------------------------------------------------------------------------
bool init(GLFWwindow* win, bool vsync) {
    S.win = win;
    S.vsync = vsync;
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Martian Seas";
    app.apiVersion = VK_API_VERSION_1_3;

    uint32_t n = 0;
    const char** glfwExt = glfwGetRequiredInstanceExtensions(&n);
    if (!glfwExt) {
        std::fprintf(stderr, "Vulkan: no Vulkan loader or surface support found\n");
        return false;
    }
    std::vector<const char*> exts(glfwExt, glfwExt + n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> avail(n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, avail.data());
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    if (hasExtension(avail, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {  // MoltenVK
        exts.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        ci.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    std::vector<const char*> layers;
    const char* dbg = std::getenv("MARTIAN_SEAS_VK_VALIDATION");
    if (dbg && *dbg && *dbg != '0') {
        vkEnumerateInstanceLayerProperties(&n, nullptr);
        std::vector<VkLayerProperties> lp(n);
        vkEnumerateInstanceLayerProperties(&n, lp.data());
        for (auto& l : lp)
            if (std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0) layers.push_back("VK_LAYER_KHRONOS_validation");
        if (layers.empty()) std::fprintf(stderr, "Vulkan: validation layer not installed\n");
        if (hasExtension(avail, VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) exts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
    ci.pApplicationInfo = &app;
    ci.enabledExtensionCount = uint32_t(exts.size());
    ci.ppEnabledExtensionNames = exts.data();
    ci.enabledLayerCount = uint32_t(layers.size());
    ci.ppEnabledLayerNames = layers.data();
    if (vkCreateInstance(&ci, nullptr, &S.instance) != VK_SUCCESS) {
        std::fprintf(stderr, "Vulkan: cannot create a Vulkan 1.3 instance\n");
        return false;
    }
    if (!layers.empty()) {
        auto make = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(S.instance, "vkCreateDebugUtilsMessengerEXT");
        if (make) {
            VkDebugUtilsMessengerCreateInfoEXT mi{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
            mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
            mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                             VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
            mi.pfnUserCallback = debugCallback;
            make(S.instance, &mi, nullptr, &S.messenger);
        }
    }
    if (glfwCreateWindowSurface(S.instance, win, nullptr, &S.surface) != VK_SUCCESS) {
        std::fprintf(stderr, "Vulkan: cannot create a window surface\n");
        return false;
    }

    // Pick a GPU: Vulkan 1.3, graphics + present on one queue, swapchains; discrete first.
    vkEnumeratePhysicalDevices(S.instance, &n, nullptr);
    std::vector<VkPhysicalDevice> gpus(n);
    vkEnumeratePhysicalDevices(S.instance, &n, gpus.data());
    int bestScore = -1;
    for (VkPhysicalDevice g : gpus) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(g, &p);
        if (p.apiVersion < VK_API_VERSION_1_3) continue;
        uint32_t en = 0;
        vkEnumerateDeviceExtensionProperties(g, nullptr, &en, nullptr);
        std::vector<VkExtensionProperties> de(en);
        vkEnumerateDeviceExtensionProperties(g, nullptr, &en, de.data());
        if (!hasExtension(de, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) continue;
        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(g, &qn, nullptr);
        std::vector<VkQueueFamilyProperties> qs(qn);
        vkGetPhysicalDeviceQueueFamilyProperties(g, &qn, qs.data());
        for (uint32_t q = 0; q < qn; ++q) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(g, q, S.surface, &present);
            if (!(qs[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !present) continue;
            int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
            if (score > bestScore) {
                bestScore = score;
                S.gpu = g;
                S.queueFamily = q;
            }
            break;
        }
    }
    if (!S.gpu) {
        std::fprintf(stderr, "Vulkan: no GPU with Vulkan 1.3 that can draw to this window\n");
        return false;
    }
    vkGetPhysicalDeviceProperties(S.gpu, &S.props);
    vkGetPhysicalDeviceMemoryProperties(S.gpu, &S.memProps);
    VkPhysicalDeviceFeatures have;
    vkGetPhysicalDeviceFeatures(S.gpu, &have);
    S.anisotropy = have.samplerAnisotropy;

    float prio = 1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = S.queueFamily;
    qi.queueCount = 1;
    qi.pQueuePriorities = &prio;
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    f13.dynamicRendering = VK_TRUE;
    f13.synchronization2 = VK_TRUE;
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.pNext = &f13;
    f2.features.samplerAnisotropy = S.anisotropy;
    std::vector<const char*> dexts = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    vkEnumerateDeviceExtensionProperties(S.gpu, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> de(n);
    vkEnumerateDeviceExtensionProperties(S.gpu, nullptr, &n, de.data());
    if (hasExtension(de, "VK_KHR_portability_subset")) dexts.push_back("VK_KHR_portability_subset");
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.pNext = &f2;
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = uint32_t(dexts.size());
    di.ppEnabledExtensionNames = dexts.data();
    if (vkCreateDevice(S.gpu, &di, nullptr, &S.device) != VK_SUCCESS) {
        std::fprintf(stderr, "Vulkan: cannot create the device\n");
        return false;
    }
    vkGetDeviceQueue(S.device, S.queueFamily, 0, &S.queue);

    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pi.queueFamilyIndex = S.queueFamily;
    VK_CHECK(vkCreateCommandPool(S.device, &pi, nullptr, &S.pool));
    pi.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    VK_CHECK(vkCreateCommandPool(S.device, &pi, nullptr, &S.oncePool));

    // Layouts: set 0 per-pass values, set 1 the texture, set 2 extra textures.
    VkDescriptorSetLayoutBinding b0{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 1;
    li.pBindings = &b0;
    VK_CHECK(vkCreateDescriptorSetLayout(S.device, &li, nullptr, &S.uboLayout));
    VkDescriptorSetLayoutBinding bt[2] = {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                                          {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    li.pBindings = bt;
    VK_CHECK(vkCreateDescriptorSetLayout(S.device, &li, nullptr, &S.texLayout));
    li.bindingCount = 2;
    VK_CHECK(vkCreateDescriptorSetLayout(S.device, &li, nullptr, &S.auxLayout));
    VkDescriptorSetLayout sets[3] = {S.uboLayout, S.texLayout, S.auxLayout};
    VkPushConstantRange pr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 3;
    pli.pSetLayouts = sets;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pr;
    VK_CHECK(vkCreatePipelineLayout(S.device, &pli, nullptr, &S.layout));
    makeModules();

    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = S.pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    for (Frame& f : S.frames) {
        VK_CHECK(vkAllocateCommandBuffers(S.device, &ai, &f.cmd));
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        VK_CHECK(vkCreateFence(S.device, &fi, nullptr, &f.fence));
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VK_CHECK(vkCreateSemaphore(S.device, &si, nullptr, &f.acquired));
        makeBuffer(kRingSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, f.ring, f.ringMem);
        VK_CHECK(vkMapMemory(S.device, f.ringMem, 0, VK_WHOLE_SIZE, 0, (void**)&f.ringPtr));
        f.uboSet = allocSet(S.uboLayout);
        VkDescriptorBufferInfo bi{f.ring, 0, sizeof(Globals)};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = f.uboSet;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        w.pBufferInfo = &bi;
        vkUpdateDescriptorSets(S.device, 1, &w, 0, nullptr);
    }

    S.texs.emplace_back();  // id 0: none
    unsigned char px[16];
    std::memset(px, 255, sizeof(px));
    S.whiteTex = createTexture(2, 2, FMT_RGBA8, px);
    if (!makeSwapchain()) S.swapDirty = true;
    float16 id = MatrixToFloatV(MatrixIdentity());
    std::memcpy(S.g.lightVP, id.v, sizeof(id.v));
    return true;
}

const char* deviceName() { return S.props.deviceName; }

void shutdown() {
    if (!S.device) return;
    vkDeviceWaitIdle(S.device);
    S.frameOpen = false;
    buryDue(true);
    for (size_t i = 1; i < S.texs.size(); ++i)
        if (S.texs[i].live) destroyTex(S.texs[i]);
    for (auto& m : S.meshes)
        if (m.live) {
            vkDestroyBuffer(S.device, m.vb, nullptr);
            vkFreeMemory(S.device, m.vm, nullptr);
            if (m.ib) vkDestroyBuffer(S.device, m.ib, nullptr), vkFreeMemory(S.device, m.im, nullptr);
        }
    for (auto& kv : S.pipelines) vkDestroyPipeline(S.device, kv.second, nullptr);
    for (auto& kv : S.samplers) vkDestroySampler(S.device, kv.second, nullptr);
    for (VkShaderModule m : S.modules)
        if (m) vkDestroyShaderModule(S.device, m, nullptr);
    for (Frame& f : S.frames) {
        vkDestroyFence(S.device, f.fence, nullptr);
        vkDestroySemaphore(S.device, f.acquired, nullptr);
        vkDestroyBuffer(S.device, f.ring, nullptr);
        vkFreeMemory(S.device, f.ringMem, nullptr);
    }
    for (VkDescriptorPool p : S.pools) vkDestroyDescriptorPool(S.device, p, nullptr);
    vkDestroyPipelineLayout(S.device, S.layout, nullptr);
    vkDestroyDescriptorSetLayout(S.device, S.uboLayout, nullptr);
    vkDestroyDescriptorSetLayout(S.device, S.texLayout, nullptr);
    vkDestroyDescriptorSetLayout(S.device, S.auxLayout, nullptr);
    vkDestroyCommandPool(S.device, S.pool, nullptr);
    vkDestroyCommandPool(S.device, S.oncePool, nullptr);
    destroySwapchain();
    if (S.swapchain) vkDestroySwapchainKHR(S.device, S.swapchain, nullptr);
    vkDestroyDevice(S.device, nullptr);
    vkDestroySurfaceKHR(S.instance, S.surface, nullptr);
    if (S.messenger) {
        auto kill = (PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(S.instance, "vkDestroyDebugUtilsMessengerEXT");
        if (kill) kill(S.instance, S.messenger, nullptr);
    }
    vkDestroyInstance(S.instance, nullptr);
    S = State{};
}

void windowResized() { S.swapDirty = true; }

int white() { return S.whiteTex; }

int createTexture(int w, int h, TexFmt fmt, const void* pixels) {
    VkFormat vf = fmt == FMT_R16F ? VK_FORMAT_R16_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
    size_t bpp = fmt == FMT_R16F ? 2 : 4;
    // A full mip chain, made now, if this format can be filtered by blits.
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(S.gpu, vf, &fp);
    VkFormatFeatureFlags need = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    int levels = 1;
    if ((fp.optimalTilingFeatures & need) == need)
        while ((std::max(w, h) >> levels) > 0) ++levels;

    int id = newTexSlot();
    Tex t;
    t.live = true;
    t.format = vf;
    t.w = w;
    t.h = h;
    t.levels = levels;
    makeImage(w, h, levels, vf, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, t.image, t.mem);
    t.view = makeView(t.image, vf, VK_IMAGE_ASPECT_COLOR_BIT, levels);

    VkDeviceSize bytes = VkDeviceSize(w) * h * bpp;
    VkBuffer sb;
    VkDeviceMemory sm;
    makeBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, sb, sm);
    void* p;
    VK_CHECK(vkMapMemory(S.device, sm, 0, bytes, 0, &p));
    std::memcpy(p, pixels, size_t(bytes));
    vkUnmapMemory(S.device, sm);

    VkCommandBuffer cmd = beginOnce();
    transition(cmd, t.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {uint32_t(w), uint32_t(h), 1};
    vkCmdCopyBufferToImage(cmd, sb, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    int mw = w, mh = h;
    for (int i = 1; i < levels; ++i) {
        transition(cmd, t.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, i - 1, 1);
        int nw = std::max(1, mw / 2), nh = std::max(1, mh / 2);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, uint32_t(i - 1), 0, 1};
        blit.srcOffsets[1] = {mw, mh, 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, uint32_t(i), 0, 1};
        blit.dstOffsets[1] = {nw, nh, 1};
        vkCmdBlitImage(cmd, t.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        transition(cmd, t.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, i - 1, 1);
        mw = nw;
        mh = nh;
    }
    transition(cmd, t.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, levels - 1, 1);
    endOnce(cmd);
    vkDestroyBuffer(S.device, sb, nullptr);
    vkFreeMemory(S.device, sm, nullptr);
    t.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    S.texs[size_t(id)] = t;
    return id;
}

int createTarget(int w, int h, bool color, bool depth) {
    int id = newTexSlot();
    Tex t;
    t.live = true;
    t.target = true;
    t.w = w;
    t.h = h;
    t.filter = TEXTURE_FILTER_BILINEAR;
    t.wrap = TEXTURE_WRAP_CLAMP;
    VkCommandBuffer cmd = beginOnce();
    if (color) {
        t.format = kHdr;
        makeImage(w, h, 1, kHdr, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                  t.image, t.mem);
        t.view = makeView(t.image, kHdr, VK_IMAGE_ASPECT_COLOR_BIT, 1);
        transition(cmd, t.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        t.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        if (depth) {
            makeImage(w, h, 1, kDepth, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, t.dimage, t.dmem);
            t.dview = makeView(t.dimage, kDepth, VK_IMAGE_ASPECT_DEPTH_BIT, 1);
        }
    } else {
        t.isDepth = true;
        t.format = kDepth;
        t.filter = TEXTURE_FILTER_POINT;
        makeImage(w, h, 1, kDepth, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, t.image, t.mem);
        t.view = makeView(t.image, kDepth, VK_IMAGE_ASPECT_DEPTH_BIT, 1);
        transition(cmd, t.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        t.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    endOnce(cmd);
    S.texs[size_t(id)] = t;
    return id;
}

void destroyTexture(int id) {
    if (id <= 0 || id >= int(S.texs.size()) || !S.texs[size_t(id)].live || id == S.whiteTex) return;
    if (S.cur == id || S.active == id) {
        flush();
        if (S.frameOpen) endActive();
        S.cur = 0;
    }
    forgetSets(id);
    Tex t = S.texs[size_t(id)];
    S.texs[size_t(id)] = Tex{};
    // the slot stays unused until the GPU is done with the image
    S.texs[size_t(id)].live = false;
    S.texs[size_t(id)].image = VK_NULL_HANDLE;
    later([t] { destroyTex(t); });
}

void setSampler(int id, int filter, int wrap) {
    if (id <= 0 || id >= int(S.texs.size()) || !S.texs[size_t(id)].live) return;
    Tex& t = S.texs[size_t(id)];
    if (filter >= 0) t.filter = filter;
    if (wrap >= 0) t.wrap = wrap;
    flush();
    forgetSets(id);
}

void useMipmaps(int id) {
    if (id <= 0 || id >= int(S.texs.size()) || !S.texs[size_t(id)].live) return;
    S.texs[size_t(id)].mipsOn = true;
    flush();
    forgetSets(id);
}

int mipLevels(int id) { return tex(id).levels; }

int createMesh(const Mesh& m) {
    if (m.vertexCount <= 0 || !m.vertices) return 0;
    std::vector<MeshVtx> v(size_t(m.vertexCount));
    for (int i = 0; i < m.vertexCount; ++i) {
        MeshVtx& o = v[size_t(i)];
        std::memcpy(o.pos, m.vertices + 3 * i, 12);
        if (m.texcoords) std::memcpy(o.uv, m.texcoords + 2 * i, 8);
        else o.uv[0] = o.uv[1] = 0;
        if (m.normals) std::memcpy(o.n, m.normals + 3 * i, 12);
        else o.n[0] = o.n[1] = 0, o.n[2] = 1;
        if (m.colors) std::memcpy(o.c, m.colors + 4 * i, 4);
        else std::memset(o.c, 255, 4);
    }
    MeshRec r;
    r.live = true;
    r.vertexCount = uint32_t(m.vertexCount);
    auto upload = [](const void* data, VkDeviceSize bytes, VkBufferUsageFlags usage, VkBuffer& buf, VkDeviceMemory& mem) {
        makeBuffer(bytes, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, buf, mem);
        VkBuffer sb;
        VkDeviceMemory sm;
        makeBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, sb, sm);
        void* p;
        VK_CHECK(vkMapMemory(S.device, sm, 0, bytes, 0, &p));
        std::memcpy(p, data, size_t(bytes));
        vkUnmapMemory(S.device, sm);
        VkCommandBuffer cmd = beginOnce();
        VkBufferCopy c{0, 0, bytes};
        vkCmdCopyBuffer(cmd, sb, buf, 1, &c);
        endOnce(cmd);
        vkDestroyBuffer(S.device, sb, nullptr);
        vkFreeMemory(S.device, sm, nullptr);
    };
    upload(v.data(), v.size() * sizeof(MeshVtx), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, r.vb, r.vm);
    if (m.indices && m.triangleCount > 0) {
        r.indexCount = uint32_t(m.triangleCount * 3);
        upload(m.indices, r.indexCount * sizeof(unsigned short), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, r.ib, r.im);
    }
    for (size_t i = 1; i < S.meshes.size(); ++i)
        if (!S.meshes[i].live && !S.meshes[i].vb) {
            S.meshes[i] = r;
            return int(i);
        }
    if (S.meshes.empty()) S.meshes.emplace_back();  // id 0: none
    S.meshes.push_back(r);
    return int(S.meshes.size() - 1);
}

void destroyMesh(int id) {
    if (id <= 0 || id >= int(S.meshes.size()) || !S.meshes[size_t(id)].live) return;
    MeshRec r = S.meshes[size_t(id)];
    S.meshes[size_t(id)].live = false;  // keeps its handles until freed, so the slot is not reused early
    later([r, id] {
        vkDestroyBuffer(S.device, r.vb, nullptr);
        vkFreeMemory(S.device, r.vm, nullptr);
        if (r.ib) {
            vkDestroyBuffer(S.device, r.ib, nullptr);
            vkFreeMemory(S.device, r.im, nullptr);
        }
        if (id < int(S.meshes.size())) S.meshes[size_t(id)] = MeshRec{};
    });
}

Globals& globals() { return S.g; }
void globalsChanged() { S.gDirty = true; }

void setScreenSize(int w, int h) {
    S.screenW = std::max(1, w);
    S.screenH = std::max(1, h);
}

int target() { return S.cur; }
int targetWidth() { return S.cur == 0 ? S.screenW : S.texs[size_t(S.cur)].w; }
int targetHeight() { return S.cur == 0 ? S.screenH : S.texs[size_t(S.cur)].h; }

void setTarget(int id) {
    if (id < 0 || id >= int(S.texs.size()) || (id > 0 && !S.texs[size_t(id)].live)) id = 0;
    if (id == S.cur) return;
    flush();
    S.cur = id;
    if (!S.in3D) set2D();
}

void set2D() {
    flush();
    S.in3D = false;
    setVP(MatrixOrtho(0, targetWidth(), targetHeight(), 0, 0, 1));
}

void set3D(Matrix view, Matrix proj) {
    flush();
    S.in3D = true;
    setVP(MatrixMultiply(view, proj));
}

bool in3D() { return S.in3D; }

void setBlend(int mode) {
    if (mode == S.blend) return;
    flush();
    S.blend = mode;
}

void setCull(bool on) {
    if (on == S.cull) return;
    flush();
    S.cull = on;
}

void setDepthWrite(bool on) {
    if (on == S.depthWrite) return;
    flush();
    S.depthWrite = on;
}

void setScissor(bool on, int x, int y, int w, int h) {
    flush();
    S.scissorOn = on;
    S.sx = x;
    S.sy = y;
    S.sw = w;
    S.sh = h;
    if (S.frameOpen && S.active >= 0 && S.active == S.cur) applyViewportScissor();
}

void setAux(int a0, int a1) {
    S.aux0 = a0;
    S.aux1 = a1;
}

void clear(Color c) {
    flush();
    if (!ensureRendering()) return;
    VkClearAttachment at[2]{};
    uint32_t n = 0;
    if (activeColor() != VK_FORMAT_UNDEFINED) {
        at[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        at[n].colorAttachment = 0;
        at[n].clearValue.color = {{c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f}};
        ++n;
    }
    if (activeDepth() != VK_FORMAT_UNDEFINED) {
        at[n].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        at[n].clearValue.depthStencil = {1.0f, 0};
        ++n;
    }
    VkClearRect r{};
    if (S.active == 0) r.rect.extent = S.swapExtent;
    else r.rect.extent = {uint32_t(S.texs[size_t(S.active)].w), uint32_t(S.texs[size_t(S.active)].h)};
    r.layerCount = 1;
    vkCmdClearAttachments(F().cmd, n, at, 1, &r);
}

void clearDepth() {
    flush();
    if (!ensureRendering() || activeDepth() == VK_FORMAT_UNDEFINED) return;
    VkClearAttachment at{};
    at.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    at.clearValue.depthStencil = {1.0f, 0};
    VkClearRect r{};
    r.rect.extent = {uint32_t(S.texs[size_t(S.active)].w), uint32_t(S.texs[size_t(S.active)].h)};
    r.layerCount = 1;
    vkCmdClearAttachments(F().cmd, 1, &at, 1, &r);
}

void drawMesh(Prog p, int meshId, const Push& push, int texId) {
    if (meshId <= 0 || meshId >= int(S.meshes.size()) || !S.meshes[size_t(meshId)].live) return;
    flush();
    if (!ensureRendering()) return;
    VkFormat cf = activeColor(), df = activeDepth();
    if ((p == PROG_DEPTH) != (cf == VK_FORMAT_UNDEFINED)) return;  // depth-only draws go to depth-only targets
    if (!bindGlobals()) return;
    bindPipe(pipeline(p, p == PROG_DEPTH ? BLEND_NONE : S.blend, cf, df));
    VkCommandBuffer cmd = F().cmd;
    if (p != PROG_DEPTH) {
        bindTex(texId);
        bindAux(S.aux0, S.aux1);
    }
    vkCmdPushConstants(cmd, S.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push), &push);
    dynState(S.cull, S.in3D && df != VK_FORMAT_UNDEFINED, S.depthWrite);
    const MeshRec& m = S.meshes[size_t(meshId)];
    VkDeviceSize off = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &m.vb, &off);
    if (m.ib) {
        vkCmdBindIndexBuffer(cmd, m.ib, 0, VK_INDEX_TYPE_UINT16);
        vkCmdDrawIndexed(cmd, m.indexCount, 1, 0, 0, 0);
    } else {
        vkCmdDraw(cmd, m.vertexCount, 1, 0, 0);
    }
}

void fullscreen(Prog p, int texId, int a0, const float p0[4], int blend) {
    flush();
    if (!ensureRendering()) return;
    VkFormat cf = activeColor();
    if (cf == VK_FORMAT_UNDEFINED) return;
    bindPipe(pipeline(p, blend, cf, activeDepth()));
    bindTex(texId);
    bindAux(a0, 0);
    Push push{};
    std::memcpy(push.p0, p0, sizeof(push.p0));
    VkCommandBuffer cmd = F().cmd;
    vkCmdPushConstants(cmd, S.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push), &push);
    dynState(false, false, false);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

void fullscreenEx(Prog p, int texId, int a0, int a1, const Push& push, int blend) {
    flush();
    if (!ensureRendering()) return;
    VkFormat cf = activeColor();
    if (cf == VK_FORMAT_UNDEFINED) return;
    if (!bindGlobals()) return;  // the sun and fog colours
    bindPipe(pipeline(p, blend, cf, activeDepth()));
    bindTex(texId);
    bindAux(a0, a1);
    VkCommandBuffer cmd = F().cmd;
    vkCmdPushConstants(cmd, S.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push), &push);
    dynState(false, false, false);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

void copyTarget(int src, int dstColor, int dstDepth) {
    flush();
    auto ok = [](int id) { return id > 0 && id < int(S.texs.size()) && S.texs[size_t(id)].live; };
    if (!ok(src)) return;
    ensureFrame();
    int resume = S.active;
    endActive();  // copies happen outside rendering
    VkCommandBuffer cmd = F().cmd;
    Tex& s = S.texs[size_t(src)];
    VkImageCopy region{};
    region.extent = {uint32_t(s.w), uint32_t(s.h), 1};
    auto copy = [&](VkImage from, VkImageLayout& fromLay, Tex& d, VkImageAspectFlags aspect, VkImageLayout back) {
        region.srcSubresource = region.dstSubresource = {aspect, 0, 0, 1};
        transition(cmd, from, aspect, fromLay, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        transition(cmd, d.image, aspect, d.layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdCopyImage(cmd, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        transition(cmd, from, aspect, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, back);
        fromLay = back;
        transition(cmd, d.image, aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        d.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    };
    if (ok(dstColor) && s.image && !s.isDepth) {
        Tex& d = S.texs[size_t(dstColor)];
        if (d.w == s.w && d.h == s.h && d.format == s.format) copy(s.image, s.layout, d, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    if (ok(dstDepth) && s.dimage) {
        Tex& d = S.texs[size_t(dstDepth)];
        if (d.isDepth && d.w == s.w && d.h == s.h) copy(s.dimage, s.dlayout, d, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
    }
    if (resume >= 0) ensureRendering();
}

Vtx* triangles(int texId, int count) {
    if (texId <= 0) texId = S.whiteTex;
    if (texId != S.batchTex) {
        flush();
        S.batchTex = texId;
    }
    size_t at = S.batch.size();
    S.batch.resize(at + size_t(count));
    return S.batch.data() + at;
}

void flush() {
    if (S.batch.empty()) return;
    std::vector<Vtx> verts;
    verts.swap(S.batch);  // so the calls below cannot recurse into this batch
    if (!ensureRendering()) return;
    VkFormat cf = activeColor(), df = activeDepth();
    if (cf == VK_FORMAT_UNDEFINED) return;
    if (!bindGlobals()) return;
    bool ok;
    VkDeviceSize bytes = verts.size() * sizeof(Vtx);
    VkDeviceSize off = ringAlloc(bytes, 16, ok);
    if (!ok) return;
    Frame& f = F();
    std::memcpy(f.ringPtr + off, verts.data(), size_t(bytes));
    bindPipe(pipeline(PROG_BATCH, S.blend, cf, df));
    bindTex(S.batchTex);
    dynState(false, S.in3D && df != VK_FORMAT_UNDEFINED, S.depthWrite && S.in3D);
    vkCmdBindVertexBuffers(f.cmd, 0, 1, &f.ring, &off);
    vkCmdDraw(f.cmd, uint32_t(verts.size()), 1, 0, 0);
    verts.clear();
    if (S.batch.empty()) S.batch.swap(verts);  // keep the allocation
}

void endFrame() {
    flush();
    if (!S.frameOpen) return;
    Frame& f = F();
    endActive();
    if (S.acquired) {
        transition(f.cmd, S.swapImages[S.imageIndex], VK_IMAGE_ASPECT_COLOR_BIT, S.swapLayouts[S.imageIndex], VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        S.swapLayouts[S.imageIndex] = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    }
    VK_CHECK(vkEndCommandBuffer(f.cmd));
    VkCommandBufferSubmitInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cbi.commandBuffer = f.cmd;
    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}, signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cbi;
    if (S.acquired) {
        wait.semaphore = f.acquired;
        wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        signal.semaphore = S.renderDone[S.imageIndex];
        signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        si.waitSemaphoreInfoCount = 1;
        si.pWaitSemaphoreInfos = &wait;
        si.signalSemaphoreInfoCount = 1;
        si.pSignalSemaphoreInfos = &signal;
    }
    VK_CHECK(vkQueueSubmit2(S.queue, 1, &si, f.fence));
    if (S.acquired) {
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &S.renderDone[S.imageIndex];
        pi.swapchainCount = 1;
        pi.pSwapchains = &S.swapchain;
        pi.pImageIndices = &S.imageIndex;
        VkResult r = vkQueuePresentKHR(S.queue, &pi);
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) S.swapDirty = true;
        else VK_CHECK(r);
    }
    S.frameOpen = false;
    S.acquired = false;
    S.active = -1;
    ++S.frameNumber;
    S.fi = (S.fi + 1) % kFrames;
}

}  // namespace vkr
