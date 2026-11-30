// Standalone NV12 import check (M6, the per-plane NV12 chroma limit): no
// FrameLink, no vkrender. Allocates N linear GBM NV12 buffers as FrameLink's
// FL_MAP_CPU rings do, imports them once (kept, one import per buffer), then
// for R rounds rewrites every buffer on the CPU (luma and chroma, new values
// each round) and copies a grid of luma and chroma texels back on the GPU.
//
//   nv12_import_repro --mode per-plane|separate|combined [--buffers N] [--rounds R]
//                     [--size WxH] [--order fill-import|import-fill] [--lazy]
// --render: allocate NV12 with GBM_BO_USE_RENDERING | LINEAR, as FrameLink's
// FL_MAP_CPU rings prefer. --transfer-only: image usage TRANSFER_SRC only.
// --reverse: import the buffers last first. --nondedicated: combined import
// without VkMemoryDedicatedAllocateInfo. --dummy K: allocate K unused NV12
// buffers before the tested ones.
// --plane-barrier: the combined image's acquire barrier names PLANE_0|PLANE_1
// (invalid for a non-disjoint image, which must use COLOR; the first runs of
// this program did this). Default: COLOR, as flVkAcquireBarriers does.
// --release: release each image back to VK_QUEUE_FAMILY_FOREIGN_EXT after
// the read, as flVkReleaseBarriers does.
// --legacy: no synchronization2 feature; vkCmdPipelineBarrier, as
// flVkAcquireBarriers/flVkReleaseBarriers callers record them.
// --framelink-ring (build with -DWITH_FRAMELINK, -Iinclude -lframelink): the
// buffers are the slots of a FrameLink FL_MAP_CPU | FL_VULKAN_IMPORT NV12
// consumer ring (flSnapshotDmabufConsumerPool) instead of this program's GBM.
// --fl-import (with --framelink-ring --mode combined): import each slot with
// FrameLink's flVkImportImage (producer side, TRANSFER_SRC, NO_VIEW, COMBINED)
// instead of this program's import.
// --fl-extensions: create the device with flVkRequiredDeviceExtensions
// (implied by --fl-import).
// --interleave: in the first round, write each buffer just before importing
// and reading it (a producer's first frame per slot), not all up front.
// --lazy: import each buffer just before its first read (as a FrameLink
// consumer does on a slot's first frame), not all buffers up front.
//
// Modes:
//   per-plane  FrameLink's FL_VK_IMPORT_PLANES path: an R8 luma image bound
//              dedicated at offset 0, and an R8G8 chroma image bound to a
//              second, non-dedicated import of the same dma-buf at the chroma
//              offset (a dedicated allocation cannot bind at an offset).
//   separate   luma and chroma in two GBM buffers (R8, GR88), each imported
//              dedicated at offset 0: a disjoint allocation.
//   combined   one G8_B8R8_2PLANE_420 image over the one buffer, explicit
//              two-plane layout, dedicated; planes read through their aspects.
//
// The chroma grid includes texels past the first 64 KiB of the chroma plane,
// where kept per-plane imports read zeros in the 6a captures.
#include <gbm.h>
#ifdef WITH_FRAMELINK
#include "framelink.h"
#include "framelink_dmabuf.h"
#include "framelink_vulkan.h"
#include <thread>
#include <chrono>
#endif
#include <drm_fourcc.h>
#include <vulkan/vulkan.h>
#include <fcntl.h>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { fprintf(stderr, "%s failed: %d (line %d)\n", #x, r_, __LINE__); exit(2); } } while (0)

static uint32_t W = 3840, H = 2160; // default: the 4K30 cell where the limit was seen; --size

struct Plane { gbm_bo* bo = nullptr; int fd = -1; uint32_t stride = 0, offset = 0; size_t size = 0; uint8_t* map = nullptr; };
struct Buf { Plane y, uv; };
struct Imp { VkImage image[2]{}; VkDeviceMemory memory[2]{}; };
#ifdef WITH_FRAMELINK
static flChannel* ch = nullptr;
static std::string ringName;
#endif

static gbm_device* openGbm() {
    for (int i = 128; i < 136; ++i) {
        char path[64]; snprintf(path, sizeof path, "/dev/dri/renderD%d", i);
        int fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        if (gbm_device* g = gbm_create_device(fd)) return g;
        close(fd);
    }
    return nullptr;
}
static uint8_t lumaFor(uint32_t b, uint32_t r) { return uint8_t(40 + (b * 37 + r * 91) % 180); }
static uint8_t uFor(uint32_t b, uint32_t r) { return uint8_t(40 + (b * 71 + r * 53) % 180); }
static uint8_t vFor(uint32_t b, uint32_t r) { return uint8_t(40 + (b * 13 + r * 29) % 180); }

static void sync(int fd, uint64_t flags) { dma_buf_sync s{flags}; ioctl(fd, DMA_BUF_IOCTL_SYNC, &s); }
static void fill(Buf& b, uint32_t buffer, uint32_t round) {
    const uint8_t y = lumaFor(buffer, round), u = uFor(buffer, round), v = vFor(buffer, round);
    sync(b.y.fd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
    if (b.uv.fd != b.y.fd) sync(b.uv.fd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
    for (uint32_t r = 0; r < H; ++r) memset(b.y.map + b.y.offset + size_t(r) * b.y.stride, y, W);
    for (uint32_t r = 0; r < H / 2; ++r) {
        uint8_t* row = b.uv.map + b.uv.offset + size_t(r) * b.uv.stride;
        for (uint32_t x = 0; x < W / 2; ++x) { row[2 * x] = u; row[2 * x + 1] = v; }
    }
    if (b.uv.fd != b.y.fd) sync(b.uv.fd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
    sync(b.y.fd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
}
// CPU view of chroma at the grid rows: how many sampled pairs hold (u, v).
static uint32_t cpuChromaOk(Buf& b, uint32_t buffer, uint32_t round) {
    sync(b.uv.fd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    static const float rows[9] = {0.0f, 0.002f, 0.004f, 0.008f, 0.03f, 0.1f, 0.3f, 0.6f, 0.95f};
    uint32_t ok = 0;
    for (uint32_t gy = 0; gy < 9; ++gy) for (uint32_t gx = 0; gx < 16; ++gx) {
        const uint8_t* t = b.uv.map + b.uv.offset + size_t(rows[gy] * (H / 2)) * b.uv.stride + size_t((2 * gx + 1) * (W / 2) / 32) * 2;
        ok += t[0] == uFor(buffer, round) && t[1] == vFor(buffer, round);
    }
    sync(b.uv.fd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
    return ok;
}
static Plane planeOf(gbm_bo* bo, int p) {
    Plane pl; pl.bo = bo; pl.fd = gbm_bo_get_fd_for_plane(bo, p); pl.stride = gbm_bo_get_stride_for_plane(bo, p);
    pl.offset = gbm_bo_get_offset(bo, p); pl.size = size_t(lseek(pl.fd, 0, SEEK_END));
    pl.map = static_cast<uint8_t*>(mmap(nullptr, pl.size, PROT_READ | PROT_WRITE, MAP_SHARED, pl.fd, 0));
    if (pl.map == MAP_FAILED) { perror("mmap"); exit(1); }
    return pl;
}

int main(int argc, char** argv) {
    uint32_t n = 4, rounds = 6; std::string mode = "per-plane", order = "fill-import"; bool lazy = false, render = false, transferOnly = false, reverse = false, nondedicated = false; uint32_t dummy = 0; bool planeBarrier = false, release = false, legacy = false, framelinkRing = false, flImport = false, flExts = false, interleave = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--buffers" && i + 1 < argc) n = atoi(argv[++i]);
        else if (a == "--rounds" && i + 1 < argc) rounds = atoi(argv[++i]);
        else if (a == "--mode" && i + 1 < argc) mode = argv[++i];
        else if (a == "--order" && i + 1 < argc) order = argv[++i];
        else if (a == "--lazy") lazy = true;
        else if (a == "--render") render = true;
        else if (a == "--reverse") reverse = true;
        else if (a == "--plane-barrier") planeBarrier = true;
        else if (a == "--release") release = true;
        else if (a == "--legacy") legacy = true;
        else if (a == "--framelink-ring") framelinkRing = true;
        else if (a == "--fl-import") flImport = flExts = true;
        else if (a == "--fl-extensions") flExts = true;
        else if (a == "--interleave") interleave = lazy = true;
        else if (a == "--nondedicated") nondedicated = true;
        else if (a == "--dummy" && i + 1 < argc) dummy = atoi(argv[++i]);
        else if (a == "--transfer-only") transferOnly = true;
        else if (a == "--size" && i + 1 < argc) { if (sscanf(argv[++i], "%ux%u", &W, &H) != 2) return 1; }
        else { fprintf(stderr, "unknown %s\n", a.c_str()); return 1; }
    }
    if (mode != "per-plane" && mode != "separate" && mode != "combined") { fprintf(stderr, "unknown mode\n"); return 1; }
    gbm_device* g = openGbm();
    if (!g) { fprintf(stderr, "no gbm device\n"); return 1; }
    for (uint32_t k = 0; k < dummy; ++k) if (!gbm_bo_create(g, W, H, GBM_FORMAT_NV12, GBM_BO_USE_LINEAR)) { fprintf(stderr, "dummy allocation failed\n"); return 1; }
    std::vector<Buf> bufs(n);
    if (framelinkRing) {
#ifdef WITH_FRAMELINK
        ringName = "nv12ring-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        flDmabufPoolSnapshot* snap = nullptr;
        if (flCreateChannelEx(ringName.c_str(), W, H, FL_FORMAT_NV12, n, FL_MAP_CPU | FL_VULKAN_IMPORT, &ch) != FL_OK ||
            flSnapshotDmabufConsumerPool(ch, &snap) != FL_OK) { fprintf(stderr, "FrameLink ring failed\n"); return 1; }
        for (uint32_t i = 0; i < n; ++i) {
            flDmabuf d{}; if (flDmabufPoolSnapshotImage(snap, i, &d) != FL_OK || d.planes != 2) { fprintf(stderr, "snapshot image failed\n"); return 1; }
            for (int p = 0; p < 2; ++p) {
                Plane& pl = p ? bufs[i].uv : bufs[i].y;
                pl.fd = fcntl(d.fd[p], F_DUPFD_CLOEXEC, 0); pl.stride = uint32_t(d.stride[p]); pl.offset = uint32_t(d.offset[p]);
                pl.size = size_t(lseek(pl.fd, 0, SEEK_END));
                pl.map = static_cast<uint8_t*>(mmap(nullptr, pl.size, PROT_READ | PROT_WRITE, MAP_SHARED, pl.fd, 0));
                if (pl.map == MAP_FAILED) { perror("mmap"); return 1; }
            }
        }
        flReleaseDmabufPoolSnapshot(snap); // the fds are duplicated; a held snapshot refuses producers
#else
        fprintf(stderr, "built without WITH_FRAMELINK\n"); return 1;
#endif
    } else
    for (auto& b : bufs) {
        if (mode == "separate") {
            gbm_bo* y = gbm_bo_create(g, W, H, GBM_FORMAT_R8, GBM_BO_USE_LINEAR);
            gbm_bo* uv = gbm_bo_create(g, W / 2, H / 2, GBM_FORMAT_GR88, GBM_BO_USE_LINEAR);
            if (!y || !uv) { fprintf(stderr, "gbm R8/GR88 allocation failed\n"); return 1; }
            b.y = planeOf(y, 0); b.uv = planeOf(uv, 0);
        } else {
            gbm_bo* bo = gbm_bo_create(g, W, H, GBM_FORMAT_NV12, render ? (GBM_BO_USE_RENDERING | GBM_BO_USE_LINEAR) : GBM_BO_USE_LINEAR);
            if (!bo || gbm_bo_get_modifier(bo) != DRM_FORMAT_MOD_LINEAR || gbm_bo_get_plane_count(bo) != 2) { fprintf(stderr, "gbm NV12 linear allocation failed\n"); return 1; }
            b.y = planeOf(bo, 0); b.uv = planeOf(bo, 1);
        }
    }
    printf("mode %s%s%s%s%s, order %s, %u buffers %ux%u, luma stride %u offset %u, chroma stride %u offset %u, same object %s\n", mode.c_str(), framelinkRing ? " (FrameLink ring)" : "", lazy ? " (lazy)" : "", render ? " (render)" : "", transferOnly ? " (transfer-only)" : "", order.c_str(), n, W, H,
           bufs[0].y.stride, bufs[0].y.offset, bufs[0].uv.stride, bufs[0].uv.offset, mode == "separate" ? "no" : "yes");

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO}; app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ici.pApplicationInfo = &app;
    VkInstance inst; CHECK(vkCreateInstance(&ici, nullptr, &inst));
    uint32_t pc = 0; vkEnumeratePhysicalDevices(inst, &pc, nullptr);
    std::vector<VkPhysicalDevice> pds(pc); vkEnumeratePhysicalDevices(inst, &pc, pds.data());
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    for (auto p : pds) { VkPhysicalDeviceProperties pr; vkGetPhysicalDeviceProperties(p, &pr); if (pr.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) { phys = p; printf("device: %s driver 0x%x\n", pr.deviceName, pr.driverVersion); break; } }
    if (!phys) { fprintf(stderr, "no discrete GPU\n"); return 1; }
    const uint32_t qf = 0; float prio = 1;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; qci.queueFamilyIndex = qf; qci.queueCount = 1; qci.pQueuePriorities = &prio;
    const char* exts[] = {VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME, VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME,
                          VK_EXT_IMAGE_DRM_FORMAT_MODIFIER_EXTENSION_NAME, VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME};
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES}; f11.samplerYcbcrConversion = VK_TRUE;
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES}; f13.synchronization2 = VK_TRUE; f13.pNext = &f11;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; dci.pNext = legacy ? (void*)&f11 : (void*)&f13;
    dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qci; dci.enabledExtensionCount = 4; dci.ppEnabledExtensionNames = exts;
#ifdef WITH_FRAMELINK
    if (flExts) { uint32_t c = 0; dci.ppEnabledExtensionNames = flVkRequiredDeviceExtensions(&c); dci.enabledExtensionCount = c; }
#endif
    VkDevice dev; CHECK(vkCreateDevice(phys, &dci, nullptr, &dev));
    VkQueue q; vkGetDeviceQueue(dev, qf, 0, &q);
    auto getFdProps = (PFN_vkGetMemoryFdPropertiesKHR)vkGetDeviceProcAddr(dev, "vkGetMemoryFdPropertiesKHR");
    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    auto pick = [&](uint32_t bits, VkMemoryPropertyFlags want) {
        int any = -1;
        for (uint32_t t = 0; t < mp.memoryTypeCount; ++t) {
            if (!(bits & (1u << t)) || (mp.memoryTypes[t].propertyFlags & want) != want) continue;
            if (!want && (mp.memoryTypes[t].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) return int(t);
            if (any < 0) any = int(t);
        }
        return any;
    };

    // Is the combined format importable as a linear dma-buf for sampling and copies?
    if (mode == "combined") {
        VkPhysicalDeviceImageDrmFormatModifierInfoEXT modInfo{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_DRM_FORMAT_MODIFIER_INFO_EXT};
        modInfo.drmFormatModifier = DRM_FORMAT_MOD_LINEAR; modInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VkPhysicalDeviceExternalImageFormatInfo extInfo{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO}; extInfo.pNext = &modInfo;
        extInfo.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
        VkPhysicalDeviceImageFormatInfo2 fi{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2}; fi.pNext = &extInfo;
        fi.format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM; fi.type = VK_IMAGE_TYPE_2D; fi.tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
        fi.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        VkExternalImageFormatProperties extProps{VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
        VkImageFormatProperties2 props{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2}; props.pNext = &extProps;
        const VkResult r = vkGetPhysicalDeviceImageFormatProperties2(phys, &fi, &props);
        const bool importable = r == VK_SUCCESS && (extProps.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT);
        printf("combined G8_B8R8_2PLANE_420 linear dma-buf, sampled+transfer: %s (result %d)\n", importable ? "importable" : "NOT importable", r);
        if (!importable) return 4;
    }

    VkCommandPoolCreateInfo cpci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; cpci.queueFamilyIndex = qf; cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool; CHECK(vkCreateCommandPool(dev, &cpci, nullptr, &pool));
    VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO}; cbai.commandPool = pool; cbai.commandBufferCount = 1;
    VkCommandBuffer cmd; CHECK(vkAllocateCommandBuffers(dev, &cbai, &cmd));
    // Readback: 144 luma bytes then 144 chroma pairs, each texel copied to a 4-byte slot.
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; bci.size = 288 * 4; bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer rb; CHECK(vkCreateBuffer(dev, &bci, nullptr, &rb));
    VkMemoryRequirements rbr; vkGetBufferMemoryRequirements(dev, rb, &rbr);
    VkMemoryAllocateInfo rba{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; rba.allocationSize = rbr.size;
    rba.memoryTypeIndex = pick(rbr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDeviceMemory rbm; CHECK(vkAllocateMemory(dev, &rba, nullptr, &rbm)); CHECK(vkBindBufferMemory(dev, rb, rbm, 0));
    uint8_t* rbp; CHECK(vkMapMemory(dev, rbm, 0, VK_WHOLE_SIZE, 0, (void**)&rbp));

    auto makeImage = [&](VkFormat format, uint32_t w, uint32_t h, const VkSubresourceLayout* layouts, uint32_t planes) {
        VkImageDrmFormatModifierExplicitCreateInfoEXT mod{VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT};
        mod.drmFormatModifier = DRM_FORMAT_MOD_LINEAR; mod.drmFormatModifierPlaneCount = planes; mod.pPlaneLayouts = layouts;
        VkExternalMemoryImageCreateInfo ext{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO}; ext.pNext = &mod; ext.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
        VkImageCreateInfo ic{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO}; ic.pNext = &ext; ic.imageType = VK_IMAGE_TYPE_2D; ic.format = format;
        ic.extent = {w, h, 1}; ic.mipLevels = 1; ic.arrayLayers = 1; ic.samples = VK_SAMPLE_COUNT_1_BIT; ic.tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
        ic.usage = transferOnly ? VkImageUsageFlags(VK_IMAGE_USAGE_TRANSFER_SRC_BIT) : VkImageUsageFlags(VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT); ic.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkImage image; CHECK(vkCreateImage(dev, &ic, nullptr, &image)); return image;
    };
    // Import `fd` for `image`, bound at `offset`; dedicated only at offset 0 (as FrameLink).
    auto bind = [&](VkImage image, int fd, VkDeviceSize offset, size_t size) {
        VkMemoryRequirements req; vkGetImageMemoryRequirements(dev, image, &req);
        VkMemoryFdPropertiesKHR fp{VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR};
        CHECK(getFdProps(dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, fd, &fp));
        VkImportMemoryFdInfoKHR imp{VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR}; imp.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
        imp.fd = fcntl(fd, F_DUPFD_CLOEXEC, 0);
        VkMemoryDedicatedAllocateInfo ded{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO}; ded.pNext = &imp; ded.image = image;
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; ai.pNext = (offset || nondedicated) ? (void*)&imp : (void*)&ded;
        ai.allocationSize = size; ai.memoryTypeIndex = pick(req.memoryTypeBits & fp.memoryTypeBits, 0);
        VkDeviceMemory m; CHECK(vkAllocateMemory(dev, &ai, nullptr, &m)); CHECK(vkBindImageMemory(dev, image, m, offset)); return m;
    };

    std::vector<Imp> imps(n);
    if (order == "fill-import" && !interleave) for (uint32_t i = 0; i < n; ++i) fill(bufs[i], i, 0);
    auto importOne = [&](uint32_t i) {
        Buf& b = bufs[i]; Imp& m = imps[i];
#ifdef WITH_FRAMELINK
        if (flImport) {
            static flChannel* producer = nullptr; static std::vector<flBuffer> slots; static flVkContext vk;
            if (!producer) {
                for (int t = 0; t < 100 && !producer; ++t) { flOpenProducer(ringName.c_str(), &producer); if (!producer) std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
                if (!producer || flVkInitContext(&vk, inst, phys, dev, vkGetInstanceProcAddr, nullptr) != FL_OK) { fprintf(stderr, "producer or context failed\n"); exit(1); }
                slots.resize(n); for (auto& sb : slots) if (flAcquireBuffer(producer, &sb, 1000) != FL_OK) { fprintf(stderr, "acquire failed\n"); exit(1); }
            }
            flBuffer* sb = nullptr; for (auto& x : slots) if (x.slot == i) sb = &x;
            flVkImportDesc desc{}; desc.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT; desc.flags = FL_VK_IMPORT_NO_VIEW | FL_VK_IMPORT_COMBINED;
            flVkImage img{}; if (!sb || flVkImportImage(&vk, producer, sb->image, &desc, &img) != FL_OK) { fprintf(stderr, "flVkImportImage failed\n"); exit(1); }
            m.image[0] = img.image[0]; m.memory[0] = img.memory[0];
            return;
        }
#endif
        if (mode == "combined") {
            VkSubresourceLayout layouts[2]{}; layouts[0].offset = b.y.offset; layouts[0].rowPitch = b.y.stride; layouts[1].offset = b.uv.offset; layouts[1].rowPitch = b.uv.stride;
            m.image[0] = makeImage(VK_FORMAT_G8_B8R8_2PLANE_420_UNORM, W, H, layouts, 2);
            m.memory[0] = bind(m.image[0], b.y.fd, 0, b.y.size);
        } else {
            VkSubresourceLayout ly{}; ly.rowPitch = b.y.stride; VkSubresourceLayout lc{}; lc.rowPitch = b.uv.stride;
            m.image[0] = makeImage(VK_FORMAT_R8_UNORM, W, H, &ly, 1);
            m.image[1] = makeImage(VK_FORMAT_R8G8_UNORM, W / 2, H / 2, &lc, 1);
            m.memory[0] = bind(m.image[0], b.y.fd, b.y.offset, b.y.size);
            m.memory[1] = bind(m.image[1], b.uv.fd, b.uv.offset, b.uv.size);
        }
    };
    if (!lazy) for (uint32_t k = 0; k < n; ++k) importOne(reverse ? n - 1 - k : k);

    if (order != "fill-import" && !interleave) for (uint32_t i = 0; i < n; ++i) fill(bufs[i], i, 0);
    // Grid rows of the chroma plane: 9 rows spread over the plane; at 4K the
    // first 64 KiB of chroma is about the first 17 rows (stride 3840).
    // A sync2 barrier, or the same as a legacy vkCmdPipelineBarrier (--legacy).
    auto emit = [&](const VkDependencyInfo& dep) {
        if (!legacy) { vkCmdPipelineBarrier2(cmd, &dep); return; }
        const VkImageMemoryBarrier2& b2 = dep.pImageMemoryBarriers[0];
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.srcAccessMask = VkAccessFlags(b2.srcAccessMask); b.dstAccessMask = VkAccessFlags(b2.dstAccessMask);
        b.oldLayout = b2.oldLayout; b.newLayout = b2.newLayout; b.srcQueueFamilyIndex = b2.srcQueueFamilyIndex;
        b.dstQueueFamilyIndex = b2.dstQueueFamilyIndex; b.image = b2.image; b.subresourceRange = b2.subresourceRange;
        const bool acquire = b2.dstQueueFamilyIndex == qf;
        vkCmdPipelineBarrier(cmd, acquire ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT,
                             acquire ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    };
    struct Read { uint32_t lumaOk, chromaOk, chromaZero; };
    auto readBack = [&](const Imp& imp, uint32_t i, uint32_t round) -> Read {
            vkResetCommandBuffer(cmd, 0);
            VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; vkBeginCommandBuffer(cmd, &bi);
            const uint32_t images = mode == "combined" ? 1 : 2;
            for (uint32_t k = 0; k < images; ++k) {
                VkImageMemoryBarrier2 acq{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
                acq.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT; acq.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
                acq.oldLayout = VK_IMAGE_LAYOUT_GENERAL; acq.newLayout = VK_IMAGE_LAYOUT_GENERAL;
                acq.srcQueueFamilyIndex = VK_QUEUE_FAMILY_FOREIGN_EXT; acq.dstQueueFamilyIndex = qf; acq.image = imp.image[k];
                acq.subresourceRange = {(mode == "combined" && planeBarrier) ? VkImageAspectFlags(VK_IMAGE_ASPECT_PLANE_0_BIT | VK_IMAGE_ASPECT_PLANE_1_BIT) : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1};
                VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO}; dep.imageMemoryBarrierCount = 1; dep.pImageMemoryBarriers = &acq;
                emit(dep);
            }
            for (uint32_t plane = 0; plane < 2; ++plane) {
                VkBufferImageCopy regions[144];
                const uint32_t pw = plane ? W / 2 : W, ph = plane ? H / 2 : H;
                for (uint32_t gy = 0, k = 0; gy < 9; ++gy) for (uint32_t gx = 0; gx < 16; ++gx, ++k) {
                    regions[k] = {}; regions[k].bufferOffset = (plane * 144 + k) * 4;
                    regions[k].imageSubresource = {mode == "combined" ? VkImageAspectFlags(plane ? VK_IMAGE_ASPECT_PLANE_1_BIT : VK_IMAGE_ASPECT_PLANE_0_BIT) : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT), 0, 0, 1};
                    // Rows weighted toward the top: 0, 4, 8, 16, then spread.
                    static const float rows[9] = {0.0f, 0.002f, 0.004f, 0.008f, 0.03f, 0.1f, 0.3f, 0.6f, 0.95f};
                    regions[k].imageOffset = {int32_t((2 * gx + 1) * pw / 32), int32_t(rows[gy] * ph), 0}; regions[k].imageExtent = {1, 1, 1};
                }
                VkImage src = mode == "combined" ? imp.image[0] : imp.image[plane];
                vkCmdCopyImageToBuffer(cmd, src, VK_IMAGE_LAYOUT_GENERAL, rb, 144, regions);
            }
            // Hand each image back to the external owner, as a FrameLink consumer does.
            if (release) for (uint32_t k = 0; k < (mode == "combined" ? 1u : 2u); ++k) {
                VkImageMemoryBarrier2 rel{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
                rel.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT; rel.srcAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
                rel.oldLayout = VK_IMAGE_LAYOUT_GENERAL; rel.newLayout = VK_IMAGE_LAYOUT_GENERAL;
                rel.srcQueueFamilyIndex = qf; rel.dstQueueFamilyIndex = VK_QUEUE_FAMILY_FOREIGN_EXT; rel.image = imp.image[k];
                rel.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO}; dep.imageMemoryBarrierCount = 1; dep.pImageMemoryBarriers = &rel;
                emit(dep);
            }
            vkEndCommandBuffer(cmd);
            VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO}; si.commandBufferCount = 1; si.pCommandBuffers = &cmd;
            memset(rbp, 0xee, 288 * 4);
            CHECK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE)); CHECK(vkQueueWaitIdle(q));
            uint32_t lumaOk = 0, chromaOk = 0, chromaZero = 0;
            for (uint32_t k = 0; k < 144; ++k) lumaOk += rbp[k * 4] == lumaFor(i, round);
            for (uint32_t k = 0; k < 144; ++k) {
                const uint8_t* t = rbp + (144 + k) * 4;
                chromaOk += t[0] == uFor(i, round) && t[1] == vFor(i, round);
                chromaZero += t[0] == 0 && t[1] == 0;
            }
            return {lumaOk, chromaOk, chromaZero};
    };
    int failures = 0;
    for (uint32_t round = 0; round < rounds; ++round) {
        if (round) for (uint32_t i = 0; i < n; ++i) fill(bufs[i], i, round);
        printf("round %u:", round);
        for (uint32_t i = 0; i < n; ++i) {
            if (interleave && round == 0) fill(bufs[i], i, 0);
            if (lazy && round == 0) importOne(i);
            const Read rd = readBack(imps[i], i, round);
            const uint32_t lumaOk = rd.lumaOk, chromaOk = rd.chromaOk, chromaZero = rd.chromaZero;
            const bool ok = lumaOk == 144 && chromaOk == 144;
            if (!ok) ++failures;
            if (ok) printf(" [%u ok]", i);
            else printf(" [%u luma %u/144 chroma %u/144 zero %u]", i, lumaOk, chromaOk, chromaZero);
            if (!ok) {
                Imp fresh = imps[i]; std::swap(fresh, imps[i]); importOne(i); std::swap(fresh, imps[i]);
                const Read again = readBack(fresh, i, round);
                printf("{cpu chroma %u/144, fresh import chroma %u/144}", cpuChromaOk(bufs[i], i, round), again.chromaOk);
            }
        }
        printf("\n");
    }
    printf("%s: %d bad reads\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 3 : 0;
}
