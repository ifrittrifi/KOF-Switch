#include "alat.h"
#include <chrono>
#include <set>
#include <string>

namespace gsvk {
#define X(n) PFN_##n n##_;
GSVK_FUNGSI(X)
#undef X
GsvkAlat A; GsvkHitung H; uint64_t detak = 1;
static void (*g_log)(const char *);
void catat(const char *f, ...)
{
    char b[1024]; va_list a; va_start(a, f); std::vsnprintf(b, sizeof b, f, a); va_end(a);
    if (g_log) g_log(b); else std::fprintf(stderr, "%s\n", b);
}
bool sekali(const char *k) { static std::set<std::string> s; return s.insert(k).second; }

static VkPhysicalDeviceMemoryProperties mp;
static uint32_t jenis(uint32_t bit, VkMemoryPropertyFlags mau, VkMemoryPropertyFlags lebih = 0)
{
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) if ((bit >> i & 1) && (mp.memoryTypes[i].propertyFlags & (mau | lebih)) == (mau | lebih)) return i;
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) if ((bit >> i & 1) && (mp.memoryTypes[i].propertyFlags & mau) == mau) return i;
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) if (bit >> i & 1) return i;
    return 0;
}
// Pengalokasi: blok 16 MB per jenis memori, daftar celah terurut. Gambar kecil banyak, jadi bukan satu alokasi per gambar.
struct Blok { VkDeviceMemory mem; uint32_t jenis; VkDeviceSize besar; std::map<VkDeviceSize, VkDeviceSize> celah; };
static std::vector<Blok> bloks;
static Potong pesan(const VkMemoryRequirements &r)
{
    const uint32_t t = jenis(r.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    for (int kali = 0; kali < 2; ++kali) {
        for (uint32_t i = 0; i < bloks.size(); ++i) {
            if (bloks[i].jenis != t) continue;
            for (auto [a, n] : bloks[i].celah) {
                const VkDeviceSize s = (a + r.alignment - 1) / r.alignment * r.alignment;
                if (s + r.size > a + n) continue;
                bloks[i].celah.erase(a);
                if (s > a) bloks[i].celah[a] = s - a;
                if (a + n > s + r.size) bloks[i].celah[s + r.size] = a + n - s - r.size;
                return {bloks[i].mem, s, r.size, i};
            }
        }
        Blok b{VK_NULL_HANDLE, t, std::max<VkDeviceSize>(16u << 20, r.size), {}};
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, b.besar, t};
        VK_OK(vkAllocateMemory_(A.alat, &ai, nullptr, &b.mem));
        b.celah[0] = b.besar; bloks.push_back(std::move(b));
    }
    return {};
}
static void lepas(const Potong &p)
{
    auto &c = bloks[p.blok].celah; auto it = c.emplace(p.awal, p.besar).first;
    if (auto n = std::next(it); n != c.end() && it->first + it->second == n->first) { it->second += n->second; c.erase(n); }
    if (it != c.begin()) if (auto s = std::prev(it); s->first + s->second == it->first) { s->second += it->second; c.erase(it); }
}
Gambar gambarBaru(int w, int h, VkFormat f, VkImageUsageFlags u, VkImageAspectFlags as)
{
    static uint64_t nomor = 0;
    Gambar g; g.w = w; g.h = h; g.fmt = f; g.nomor = ++nomor;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D; ci.format = f; ci.extent = {uint32_t(w), uint32_t(h), 1}; ci.mipLevels = ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT; ci.usage = u;
    VK_OK(vkCreateImage_(A.alat, &ci, nullptr, &g.img));
    VkMemoryRequirements r; vkGetImageMemoryRequirements_(A.alat, g.img, &r);
    g.p = pesan(r); VK_OK(vkBindImageMemory_(A.alat, g.img, g.p.mem, g.p.awal));
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = g.img; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = f; vi.subresourceRange = {as, 0, 1, 0, 1};
    VK_OK(vkCreateImageView_(A.alat, &vi, nullptr, &g.view));
    return g;
}
struct Sampah { Gambar g; VkFramebuffer fb; uint64_t sejak; };
static std::vector<Sampah> sampah;
void gambarBuang(Gambar &g, VkFramebuffer fb) { if (g || fb) sampah.push_back({g, fb, detak}); g = Gambar{}; }
static void bersihkan(bool semua)
{
    for (size_t i = 0; i < sampah.size();) {
        if (!semua && detak - sampah[i].sejak <= SLOT) { ++i; continue; }
        if (sampah[i].fb) vkDestroyFramebuffer_(A.alat, sampah[i].fb, nullptr);
        if (sampah[i].g) {
            vkDestroyImageView_(A.alat, sampah[i].g.view, nullptr); vkDestroyImage_(A.alat, sampah[i].g.img, nullptr); lepas(sampah[i].g.p);
        }
        sampah[i] = sampah.back(); sampah.pop_back();
    }
}
void tataLetak(VkCommandBuffer c, const Gambar &g, VkImageLayout dari, VkImageLayout ke, VkImageAspectFlags as)
{
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = dari == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = dari; b.newLayout = ke; b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = g.img; b.subresourceRange = {as, 0, 1, 0, 1};
    vkCmdPipelineBarrier_(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
}

struct Besar { VkBuffer buf; uint8_t *p; VkDeviceSize n; };
struct Slot { VkCommandPool kolam; VkCommandBuffer cmd[2]; VkFence pagar; bool jalan; std::vector<Besar> besar; size_t ke; VkDeviceSize isi; };
static Slot slots[SLOT]; static unsigned kini;
static void mulaiSlot()
{
    Slot &s = slots[kini];
    if (s.jalan) {
        const auto t = std::chrono::steady_clock::now();
        VK_OK(vkWaitForFences_(A.alat, 1, &s.pagar, VK_TRUE, UINT64_MAX)); VK_OK(vkResetFences_(A.alat, 1, &s.pagar));
        H.detikTunggu += std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); s.jalan = false;
    }
    s.ke = 0; s.isi = 0;
    VK_OK(vkResetCommandPool_(A.alat, s.kolam, 0));
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    for (auto c : s.cmd) VK_OK(vkBeginCommandBuffer_(c, &bi));
}
Kepingan bufferTetap(VkDeviceSize n)
{
    Besar b{}; b.n = n;
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; bi.size = b.n;
    bi.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VK_OK(vkCreateBuffer_(A.alat, &bi, nullptr, &b.buf));
    VkMemoryRequirements r; vkGetBufferMemoryRequirements_(A.alat, b.buf, &r);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size,
        jenis(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    VkDeviceMemory m; VK_OK(vkAllocateMemory_(A.alat, &ai, nullptr, &m)); VK_OK(vkBindBufferMemory_(A.alat, b.buf, m, 0));
    VK_OK(vkMapMemory_(A.alat, m, 0, VK_WHOLE_SIZE, 0, (void **)&b.p));
    return {b.buf, b.p, 0};
}
Kepingan ambil(VkDeviceSize n, VkDeviceSize rata)
{
    Slot &s = slots[kini];
    for (;;) {
        const VkDeviceSize a = (s.isi + rata - 1) / rata * rata;
        if (s.ke < s.besar.size() && a + n <= s.besar[s.ke].n) { s.isi = a + n; return {s.besar[s.ke].buf, s.besar[s.ke].p + a, a}; }
        if (s.ke + 1 < s.besar.size()) { ++s.ke; s.isi = 0; continue; }
        const Kepingan k = bufferTetap(std::max<VkDeviceSize>(4u << 20, n));
        s.besar.push_back({k.buf, k.p, std::max<VkDeviceSize>(4u << 20, n)}); s.ke = s.besar.size() - 1; s.isi = 0;
    }
}
VkCommandBuffer cmdUtama() { return slots[kini].cmd[1]; }
VkCommandBuffer cmdMuat() { return slots[kini].cmd[0]; }
void kirim(bool tunggu)
{
    Slot &s = slots[kini];
    for (auto c : s.cmd) VK_OK(vkEndCommandBuffer_(c));
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO}; si.commandBufferCount = 2; si.pCommandBuffers = s.cmd;
    VK_OK(vkQueueSubmit_(A.antre, 1, &si, s.pagar)); s.jalan = true;
    if (tunggu) VK_OK(vkWaitForFences_(A.alat, 1, &s.pagar, VK_TRUE, UINT64_MAX));
    ++detak; kini = (kini + 1) % SLOT; mulaiSlot(); bersihkan(false);
}
bool alatSiap(const GsvkAlat &a, void (*log)(const char *))
{
    A = a; g_log = log;
#define X(n) n##_ = (PFN_##n)A.gdpa(A.alat, #n); if (!n##_) { catat("[gsvk] fungsi %s tidak ada", #n); return false; }
    GSVK_FUNGSI(X)
#undef X
    ((PFN_vkGetPhysicalDeviceMemoryProperties)A.gipa(A.instance, "vkGetPhysicalDeviceMemoryProperties"))(A.fisik, &mp);
    for (Slot &s : slots) {
        VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; ci.queueFamilyIndex = A.keluarga;
        VK_OK(vkCreateCommandPool_(A.alat, &ci, nullptr, &s.kolam));
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, s.kolam, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 2};
        VK_OK(vkAllocateCommandBuffers_(A.alat, &ai, s.cmd));
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; VK_OK(vkCreateFence_(A.alat, &fi, nullptr, &s.pagar));
    }
    mulaiSlot();
    return true;
}
}
GsvkHitung gsvk_hitung() { return gsvk::H; }
