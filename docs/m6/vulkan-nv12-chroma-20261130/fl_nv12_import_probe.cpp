// The NV12 import check through FrameLink itself: an FL_MAP_CPU NV12 channel,
// a producer that writes luma and chroma on the CPU (flImageMapPlanes), and a
// consumer that keeps one flVkImportImage import per slot (as the relay
// harness's keep-import mode did) and copies a grid of luma and chroma texels
// back on the GPU each frame. Frames are produced in batches of pool - 2 that
// stay unread (receive queue pool - 2) before they are consumed, so the
// producer writes into distinct slots; produced one at a time, every frame
// reused slot 0 and only one import was ever made (the first version did that).
//
//   fl_nv12_import_probe --import default|planes|combined [--size WxH] [--pool N] [--frames F]
//
// default: flVkImportImage's choice (combined when importable, else planes).
#include "framelink.h"
#include "framelink_vulkan.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(2); } } while (0)

static uint8_t lumaFor(uint64_t f) { return uint8_t(40 + (f * 37) % 180); }
static uint8_t uFor(uint64_t f) { return uint8_t(40 + (f * 71) % 180); }
static uint8_t vFor(uint64_t f) { return uint8_t(40 + (f * 13 + 7) % 180); }

int main(int argc, char** argv) {
    uint32_t W = 3840, H = 2160, pool = 4, frames = 24; std::string mode = "default";
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--import" && i + 1 < argc) mode = argv[++i];
        else if (a == "--size" && i + 1 < argc) CHECK(sscanf(argv[++i], "%ux%u", &W, &H) == 2);
        else if (a == "--pool" && i + 1 < argc) pool = atoi(argv[++i]);
        else if (a == "--frames" && i + 1 < argc) frames = atoi(argv[++i]);
        else { fprintf(stderr, "unknown %s\n", a.c_str()); return 1; }
    }
    const uint32_t importFlags = FL_VK_IMPORT_NO_VIEW | (mode == "planes" ? FL_VK_IMPORT_PLANES : mode == "combined" ? FL_VK_IMPORT_COMBINED : 0u);

    const std::string name = "nv12probe-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    flChannel *consumer = nullptr, *producer = nullptr;
    CHECK(flCreateChannelEx(name.c_str(), W, H, FL_FORMAT_NV12, pool, FL_MAP_CPU | FL_VULKAN_IMPORT, &consumer) == FL_OK);
    for (int i = 0; i < 100 && !producer; ++i) { flOpenProducer(name.c_str(), &producer); if (!producer) std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    CHECK(producer);

    // Vulkan: one device on the discrete GPU with FrameLink's extensions.
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO}; app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ici.pApplicationInfo = &app;
    VkInstance inst; CHECK(vkCreateInstance(&ici, nullptr, &inst) == VK_SUCCESS);
    uint32_t pc = 0; vkEnumeratePhysicalDevices(inst, &pc, nullptr);
    std::vector<VkPhysicalDevice> pds(pc); vkEnumeratePhysicalDevices(inst, &pc, pds.data());
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    for (auto p : pds) { VkPhysicalDeviceProperties pr; vkGetPhysicalDeviceProperties(p, &pr); if (pr.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) { phys = p; printf("device: %s driver 0x%x\n", pr.deviceName, pr.driverVersion); break; } }
    CHECK(phys);
    uint32_t extCount = 0; const char* const* exts = flVkRequiredDeviceExtensions(&extCount);
    const uint32_t qf = 0; float prio = 1;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; qci.queueFamilyIndex = qf; qci.queueCount = 1; qci.pQueuePriorities = &prio;
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES}; f11.samplerYcbcrConversion = VK_TRUE;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; dci.pNext = &f11; dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = extCount; dci.ppEnabledExtensionNames = exts;
    VkDevice dev; CHECK(vkCreateDevice(phys, &dci, nullptr, &dev) == VK_SUCCESS);
    VkQueue q; vkGetDeviceQueue(dev, qf, 0, &q);
    flVkContext vk; CHECK(flVkInitContext(&vk, inst, phys, dev, vkGetInstanceProcAddr, nullptr) == FL_OK);

    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    VkCommandPoolCreateInfo cpci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; cpci.queueFamilyIndex = qf; cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool cpool; CHECK(vkCreateCommandPool(dev, &cpci, nullptr, &cpool) == VK_SUCCESS);
    VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO}; cbai.commandPool = cpool; cbai.commandBufferCount = 1;
    VkCommandBuffer cmd; CHECK(vkAllocateCommandBuffers(dev, &cbai, &cmd) == VK_SUCCESS);
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; bci.size = 288 * 4; bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer rb; CHECK(vkCreateBuffer(dev, &bci, nullptr, &rb) == VK_SUCCESS);
    VkMemoryRequirements rbr; vkGetBufferMemoryRequirements(dev, rb, &rbr);
    uint32_t type = 0; for (; type < mp.memoryTypeCount; ++type) if ((rbr.memoryTypeBits & (1u << type)) && (mp.memoryTypes[type].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) == (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) break;
    VkMemoryAllocateInfo rba{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; rba.allocationSize = rbr.size; rba.memoryTypeIndex = type;
    VkDeviceMemory rbm; CHECK(vkAllocateMemory(dev, &rba, nullptr, &rbm) == VK_SUCCESS); CHECK(vkBindBufferMemory(dev, rb, rbm, 0) == VK_SUCCESS);
    uint8_t* rbp; CHECK(vkMapMemory(dev, rbm, 0, VK_WHOLE_SIZE, 0, (void**)&rbp) == VK_SUCCESS);

    const uint32_t batch = pool > 3 ? pool - 2 : 1;
    if (batch > 1) CHECK(flSetReceiveQueue(consumer, batch) == FL_OK);
    std::map<uint32_t, flVkImage> imports;
    int bad = 0; std::string path;
    for (uint64_t first = 0; first < frames; first += batch) {
    for (uint64_t f = first; f < first + batch && f < frames; ++f) {
        // Produce frame f: every luma byte lumaFor(f), every chroma pair (uFor, vFor).
        flBuffer b{}; CHECK(flAcquireBuffer(producer, &b, 2000) == FL_OK);
        flMappedImage view{}; CHECK(flImageMapPlanes(b.image, &view) == FL_OK && view.planes == 2);
        for (uint32_t y = 0; y < H; ++y) memset((uint8_t*)view.plane[0].pixels + size_t(y) * view.plane[0].stride, lumaFor(f), W);
        for (uint32_t y = 0; y < H / 2; ++y) { uint8_t* row = (uint8_t*)view.plane[1].pixels + size_t(y) * view.plane[1].stride; for (uint32_t x = 0; x < W / 2; ++x) { row[2 * x] = uFor(f); row[2 * x + 1] = vFor(f); } }
        flImageUnmap(b.image);
        CHECK(flSubmit(producer, &b, int64_t(f)) == FL_OK);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    for (uint64_t f = first; f < first + batch && f < frames; ++f) {
        flFrame fr{}; CHECK(flAcquireFrame(consumer, &fr, 2000) == FL_OK && fr.ptsNs == int64_t(f));
        auto it = imports.find(fr.slot);
        if (it == imports.end()) {
            flVkImportDesc desc{}; desc.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT; desc.flags = importFlags;
            flVkImage img{}; const flResult r = flVkImportImage(&vk, consumer, fr.image, &desc, &img);
            if (r != FL_OK) { printf("import %s: %s\n", mode.c_str(), flResultString(r)); return 4; }
            it = imports.emplace(fr.slot, img).first;
            path = img.imageCount == 2 ? "per-plane" : "combined";
        }
        const flVkImage& img = it->second;
        vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; vkBeginCommandBuffer(cmd, &bi);
        VkImageMemoryBarrier acq[2]; const uint32_t na = flVkAcquireBarriers(&img, qf, VK_IMAGE_LAYOUT_GENERAL, VK_ACCESS_TRANSFER_READ_BIT, 0, acq);
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, na, acq);
        for (uint32_t plane = 0; plane < 2; ++plane) {
            VkBufferImageCopy regions[144];
            const uint32_t pw = plane ? W / 2 : W, ph = plane ? H / 2 : H;
            static const float rows[9] = {0.0f, 0.002f, 0.004f, 0.008f, 0.03f, 0.1f, 0.3f, 0.6f, 0.95f};
            for (uint32_t gy = 0, k = 0; gy < 9; ++gy) for (uint32_t gx = 0; gx < 16; ++gx, ++k) {
                regions[k] = {}; regions[k].bufferOffset = (plane * 144 + k) * 4;
                regions[k].imageSubresource = {img.imageCount == 2 ? VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT) : VkImageAspectFlags(plane ? VK_IMAGE_ASPECT_PLANE_1_BIT : VK_IMAGE_ASPECT_PLANE_0_BIT), 0, 0, 1};
                regions[k].imageOffset = {int32_t((2 * gx + 1) * pw / 32), int32_t(rows[gy] * ph), 0}; regions[k].imageExtent = {1, 1, 1};
            }
            vkCmdCopyImageToBuffer(cmd, img.imageCount == 2 ? img.image[plane] : img.image[0], VK_IMAGE_LAYOUT_GENERAL, rb, 144, regions);
        }
        VkImageMemoryBarrier rel[2]; const uint32_t nr = flVkReleaseBarriers(&img, qf, VK_IMAGE_LAYOUT_GENERAL, VK_ACCESS_TRANSFER_READ_BIT, rel);
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, nr, rel);
        vkEndCommandBuffer(cmd);
        memset(rbp, 0xee, 288 * 4);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO}; si.commandBufferCount = 1; si.pCommandBuffers = &cmd;
        CHECK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE) == VK_SUCCESS); CHECK(vkQueueWaitIdle(q) == VK_SUCCESS);
        uint32_t lumaOk = 0, chromaOk = 0, chromaZero = 0;
        for (uint32_t k = 0; k < 144; ++k) lumaOk += rbp[k * 4] == lumaFor(f);
        for (uint32_t k = 0; k < 144; ++k) { const uint8_t* t = rbp + (144 + k) * 4; chromaOk += t[0] == uFor(f) && t[1] == vFor(f); chromaZero += !t[0] && !t[1]; }
        const bool ok = lumaOk == 144 && chromaOk == 144;
        if (!ok) ++bad;
        printf("frame %2llu slot %u: %s", (unsigned long long)f, fr.slot, ok ? "ok" : "BAD");
        if (!ok) printf(" luma %u/144 chroma %u/144 zero %u", lumaOk, chromaOk, chromaZero);
        printf("\n");
        CHECK(flRelease(consumer, &fr) == FL_OK);
    }
    }
    printf("import %s (path %s), %ux%u pool %u, %zu slots imported: %s, %d bad frames of %u\n", mode.c_str(), path.c_str(), W, H, pool, imports.size(), bad ? "FAIL" : "PASS", bad, frames);
    for (auto& kv : imports) flVkDestroyImage(&vk, &kv.second);
    flClose(producer); flClose(consumer);
    return bad ? 3 : 0;
}
