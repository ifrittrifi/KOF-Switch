// Layar Vulkan tanpa jendela untuk simulasi (SwiftShader atau GPU apa pun). Potret diambil dari gambar layar.
//   KOF_REKAM=awalan  alat ukur seperti di Switch (perekam.h): awalan-1.zip
//   KOF_POTRET=dir:detik  KOF_LAYAR=1280x960  KOF_GSCPU=1 (kembali ke GS perangkat lunak untuk pembanding)
#include "gsvk.h"
#include "ukur_kof.h"
#include "profil_kof.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>
extern std::atomic<uint64_t> g_kofVsync;
extern std::unique_ptr<GSRasterBackend> (*g_buatPerender)();
bool kofLewatiPada(uint64_t vsync);
extern void (*g_utasMulai)(const char *);
namespace {
#define F(X) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkQueueSubmit) X(vkQueueWaitIdle) X(vkCmdPipelineBarrier) X(vkCmdCopyImageToBuffer)
#define X(n) PFN_##n n##_;
F(X)
#undef X
GsvkAlat a; VkImage gbr; VkBuffer buf; uint8_t *peta; VkCommandBuffer cmd; VkExtent2D luas{1280, 960}; std::string dir; double tiap = 0, nanti = 0;
#define CEK(x) do { VkResult r = (x); if (r) { std::fprintf(stderr, "[layar] vk %d baris %d\n", r, __LINE__); return false; } } while (0)
bool siap()
{
    void *l = dlopen("libvulkan.so.1", RTLD_NOW); if (!l) { std::fprintf(stderr, "[layar] libvulkan tidak ada\n"); return false; }
    a.gipa = (PFN_vkGetInstanceProcAddr)dlsym(l, "vkGetInstanceProcAddr");
#define I(n) auto n = (PFN_##n)a.gipa(a.instance, #n);
#define D(n) auto n = (PFN_##n)a.gdpa(a.alat, #n);
    I(vkCreateInstance) VkApplicationInfo ap{VK_STRUCTURE_TYPE_APPLICATION_INFO}; ap.apiVersion = VK_API_VERSION_1_1;
    std::vector<const char *> lapis; if (std::getenv("KOF_VALIDASI")) lapis.push_back("VK_LAYER_KHRONOS_validation");
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ic.pApplicationInfo = &ap; ic.enabledLayerCount = lapis.size(); ic.ppEnabledLayerNames = lapis.data(); CEK(vkCreateInstance(&ic, nullptr, &a.instance));
    I(vkEnumeratePhysicalDevices) I(vkCreateDevice) I(vkGetPhysicalDeviceMemoryProperties) a.gdpa = (PFN_vkGetDeviceProcAddr)a.gipa(a.instance, "vkGetDeviceProcAddr");
    uint32_t n = 1; vkEnumeratePhysicalDevices(a.instance, &n, &a.fisik); if (!a.fisik) return false;
    float p = 1; VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; q.queueCount = 1; q.pQueuePriorities = &p; VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; dc.queueCreateInfoCount = 1; dc.pQueueCreateInfos = &q; CEK(vkCreateDevice(a.fisik, &dc, nullptr, &a.alat));
#define X(n) n##_ = (PFN_##n)a.gdpa(a.alat, #n);
    F(X)
#undef X
    D(vkGetDeviceQueue) D(vkCreateCommandPool) D(vkAllocateCommandBuffers) D(vkCreateImage) D(vkGetImageMemoryRequirements) D(vkAllocateMemory) D(vkBindImageMemory) D(vkCreateBuffer) D(vkGetBufferMemoryRequirements) D(vkBindBufferMemory) D(vkMapMemory)
    vkGetDeviceQueue(a.alat, 0, 0, &a.antre); VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(a.fisik, &mp);
    auto jenis = [&](uint32_t b, VkMemoryPropertyFlags w) { for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) if ((b >> i & 1) && (mp.memoryTypes[i].propertyFlags & w) == w) return i; return 0u; };
    VkImageCreateInfo im{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO}; im.imageType = VK_IMAGE_TYPE_2D; im.format = VK_FORMAT_R8G8B8A8_UNORM; im.extent = {luas.width, luas.height, 1}; im.mipLevels = im.arrayLayers = 1; im.samples = VK_SAMPLE_COUNT_1_BIT; im.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT; CEK(vkCreateImage(a.alat, &im, nullptr, &gbr));
    VkMemoryRequirements r; vkGetImageMemoryRequirements(a.alat, gbr, &r); VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, jenis(r.memoryTypeBits, 0)}; VkDeviceMemory m; CEK(vkAllocateMemory(a.alat, &ai, nullptr, &m)); vkBindImageMemory(a.alat, gbr, m, 0);
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; bi.size = luas.width * luas.height * 4; bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT; CEK(vkCreateBuffer(a.alat, &bi, nullptr, &buf)); vkGetBufferMemoryRequirements(a.alat, buf, &r);
    ai.allocationSize = r.size; ai.memoryTypeIndex = jenis(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); CEK(vkAllocateMemory(a.alat, &ai, nullptr, &m)); vkBindBufferMemory(a.alat, buf, m, 0); CEK(vkMapMemory(a.alat, m, 0, VK_WHOLE_SIZE, 0, (void **)&peta));
    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; pc.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; VkCommandPool pool; CEK(vkCreateCommandPool(a.alat, &pc, nullptr, &pool)); VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1}; CEK(vkAllocateCommandBuffers(a.alat, &ca, &cmd));
    return true;
}
struct LayarSim : GsvkLayar {
    void batas(VkImageLayout d, VkImageLayout k) { VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER}; b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT; b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT; b.oldLayout = d; b.newLayout = k; b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; b.image = gbr; b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}; vkCmdPipelineBarrier_(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b); }
    bool mulai(VkCommandBuffer &c, VkImage &g, VkExtent2D &l, uint64_t vsync) override
    {
        const double t = vsync / 60.0; m_uji = 0;
        if (ujiDir.empty() && std::getenv("GSVK_UJI")) { const std::string s = std::getenv("GSVK_UJI"); const size_t c = s.find(':'); ujiDir = s.substr(0, c); for (size_t i = c; i != std::string::npos && i + 1 < s.size(); i = s.find(',', i + 1)) uji.push_back(std::strtoull(&s[i + 1], nullptr, 10)); }
        if (!uji.empty() && vsync >= uji.front()) { m_uji = uji.front(); uji.erase(uji.begin()); }
        if (!m_uji && (tiap <= 0 || t < nanti)) return false;      // hanya frame yang dipotret yang perlu dirakit
        while (tiap > 0 && nanti <= t) nanti += tiap;
        m_t = t; VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; vkBeginCommandBuffer_(cmd, &b); batas(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL); c = cmd; g = gbr; l = luas; return true;
    }
    void selesai() override
    {
        batas(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); VkBufferImageCopy r{}; r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; r.imageExtent = {luas.width, luas.height, 1}; vkCmdCopyImageToBuffer_(cmd, gbr, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &r); vkEndCommandBuffer_(cmd);
        VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO}; s.commandBufferCount = 1; s.pCommandBuffers = &cmd; vkQueueSubmit_(a.antre, 1, &s, VK_NULL_HANDLE); vkQueueWaitIdle_(a.antre);
        char n[512]; if (m_uji) std::snprintf(n, sizeof n, "%s/%05llu_vulkan.ppm", ujiDir.c_str(), (unsigned long long)m_uji); else std::snprintf(n, sizeof n, "%s/%07.2f.ppm", dir.c_str(), m_t); FILE *f = std::fopen(n, "wb"); if (!f) return; std::fprintf(f, "P6\n%u %u\n255\n", luas.width, luas.height); std::vector<uint8_t> o(size_t(luas.width) * luas.height * 3); for (size_t i = 0; i < size_t(luas.width) * luas.height; ++i) std::memcpy(&o[i * 3], peta + i * 4, 3); std::fwrite(o.data(), 1, o.size(), f); std::fclose(f);
    }
    double m_t = 0; uint64_t m_uji = 0; std::string ujiDir; std::vector<uint64_t> uji;
};
std::unique_ptr<GSRasterBackend> buat()
{
    if (std::getenv("KOF_GSCPU")) return nullptr;
    if (const char *e = std::getenv("KOF_LAYAR")) std::sscanf(e, "%ux%u", &luas.width, &luas.height);
    if (const char *e = std::getenv("KOF_POTRET")) { const std::string s = e; const size_t c = s.rfind(':'); dir = s.substr(0, c); tiap = c == std::string::npos ? 5 : std::atof(s.c_str() + c + 1); }
    if (!siap()) return nullptr;
    static LayarSim l; GsvkAturan r; r.layar = &l; r.profil = kofProfil(); r.lewati = kofLewatiPada; r.jalurKlip = [](bool b) { static const bool tanpa = std::getenv("KOF_TANPAKLIP") != nullptr; g_asliBoleh.store(b && !tanpa, std::memory_order_relaxed); }; r.utas = [](const char *n) { if (g_utasMulai) g_utasMulai(n); }; r.folder = std::getenv("KOF_CACHE"); if (const char *e = std::getenv("KOF_SKALA")) r.skala = std::atoi(e);
    if (const char *e = std::getenv("KOF_REKAM")) { static UkurKof u; perekam::Atur k; k.awalan = e; k.versi = "KOF-Switch simulasi"; perekam::mulai(k); r.ukur = &u; }
    return gsvk_buat(a, r);
}
}
bool g_simVulkan = (g_buatPerender = buat, true);
