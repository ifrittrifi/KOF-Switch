// Fungsi GPU yang dipakai gsvk (GSVK_FUNGSI di gsvk/alat.h), dikerjakan langsung dengan deko3d.
// Hanya bagian yang dipakai gsvk yang ada di sini; ini bukan Vulkan lengkap. Semua dipanggil dari satu thread (thread GS).
#include "gsdk.h"
#include <deko3d.h>
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#define GSDK_TEKS2(x) #x
#define GSDK_TEKS(x) GSDK_TEKS2(x)
asm(".section .rodata\n.balign 256\n.global gsdk_arsip\ngsdk_arsip:\n.incbin \"" GSDK_TEKS(GSDK_ARSIP) "\"\n.global gsdk_arsip_akhir\ngsdk_arsip_akhir:\n.byte 0\n.previous\n");
extern "C" const uint8_t gsdk_arsip[], gsdk_arsip_akhir[];

namespace {
constexpr uint32_t UBO = 256, N_GAMBAR = 16384, N_SAMPEL = 16, KEPING = 64u << 10;
// Jenis memori yang dilaporkan ke gsvk. Target berkompresi punya blok sendiri: jenis halamannya berbeda dari tekstur biasa.
enum { M_TARGET, M_GAMBAR, M_CPU };

GsdkAtur g_atur;
DkDevice g_dk; DkQueue g_q;
void catat(const char *f, ...)
{
    char b[512]; va_list a; va_start(a, f); std::vsnprintf(b, sizeof b, f, a); va_end(a);
    if (g_atur.log) g_atur.log(b); else { std::printf("%s\n", b); std::fflush(stdout); }
}
void salahDk(void *, const char *di, DkResult r, const char *pesan)
{
    if (r == DkResult_Success) { catat("[deko3d] peringatan %s: %s", di, pesan); return; }
    catat("[deko3d] gagal %s: %d %s", di, int(r), pesan); std::fflush(stdout); std::abort();
}

struct Mem { DkMemBlock b; uint8_t *cpu; DkGpuAddr gpu; uint32_t n; };
Mem memori(uint32_t n, uint32_t tanda)
{
    DkMemBlockMaker m; dkMemBlockMakerDefaults(&m, g_dk, (n + DK_MEMBLOCK_ALIGNMENT - 1) & ~(DK_MEMBLOCK_ALIGNMENT - 1u)); m.flags = tanda;
    Mem r{dkMemBlockCreate(&m), nullptr, 0, m.size};
    if (!r.b) { catat("[deko3d] memori %u KB gagal", m.size >> 10); std::abort(); }
    if (tanda & DkMemBlockFlags_CpuAccessMask) r.cpu = static_cast<uint8_t *>(dkMemBlockGetCpuAddr(r.b));
    r.gpu = dkMemBlockGetGpuAddr(r.b); return r;
}
constexpr uint32_t DUA = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;

struct Img { DkImageLayout tata; DkImage img; DkImageView lihat; uint32_t w, h; bool z, kompres, dipakai; };
struct Lihat { Img *g; uint32_t nomor; };
struct Buf { uint32_t n; DkGpuAddr gpu; };
struct Bingkai { Img *c, *z; };
struct Pagar { DkFence f; };
struct Set { DkResHandle h[2]; };
struct Kolam { std::vector<Set> isi; size_t n; };
struct Shader { DkShader s; };
struct Pipa {
    const DkShader *s[2]; bool serba; int32_t nilai[16];
    DkColorState warna; DkColorWriteState tulis; uint32_t campur[7]; DkDepthStencilState dalam; uint32_t langkah;
};

Mem g_ubo, g_desG, g_desS, g_wkt; uint32_t g_nWkt = 0; double g_detikGpu = 0; std::vector<uint32_t> g_kosong; uint32_t g_nSampel = 0;
std::unordered_map<uint32_t, Shader> g_shader;

// ---- perekam perintah ----
struct Cmd {
    DkCmdBuf cb = nullptr; std::vector<Mem> mem; size_t ke = 0; DkCmdList daftar = 0;
    int tunda = -1; uint32_t batal = 0;                  // barrier digabung sampai perintah berikutnya yang benar-benar bekerja
    const Pipa *pipa = nullptr; DkScissor gunting{}; bool adaGunting = false;
    void tambah(size_t perlu)
    {
        const uint32_t n = uint32_t(std::max<size_t>(KEPING, perlu));
        while (ke < mem.size() && mem[ke].n < n) ++ke;
        if (ke == mem.size()) mem.push_back(memori(n, DUA));
        dkCmdBufAddMemory(cb, mem[ke].b, 0, mem[ke].n); ++ke;
    }
    // waktu GPU: cap waktu di awal dan akhir tiap daftar, dibaca saat Cmd dipakai lagi (pemakainya sudah menunggu GPU selesai)
    uint32_t wkt = 0; bool adaWkt = false;
    void buat()
    {
        wkt = g_nWkt++ % 32 * 32; DkCmdBufMaker m; dkCmdBufMakerDefaults(&m, g_dk); m.userData = this;
        m.cbAddMem = [](void *u, DkCmdBuf, size_t n) { static_cast<Cmd *>(u)->tambah(n); }; cb = dkCmdBufCreate(&m);
    }
    void mulai()
    {
        if (adaWkt) {
            uint64_t a, b; std::memcpy(&a, g_wkt.cpu + wkt + 8, 8); std::memcpy(&b, g_wkt.cpu + wkt + 24, 8);
            if (b > a && dkTimestampToNs(b - a) < 1000000000ull) g_detikGpu += double(dkTimestampToNs(b - a)) * 1e-9;
        }
        dkCmdBufClear(cb); ke = 0; tambah(0);            // clear() saja kembali ke kepingan terakhir, bukan yang pertama
        dkCmdBufReportCounter(cb, DkCounter_Timestamp, g_wkt.gpu + wkt);
        tunda = -1; batal = 0; pipa = nullptr; adaGunting = false; daftar = 0;
        dkCmdBufBindImageDescriptorSet(cb, g_desG.gpu, N_GAMBAR); dkCmdBufBindSamplerDescriptorSet(cb, g_desS.gpu, N_SAMPEL);
        for (DkStage s : {DkStage_Vertex, DkStage_Fragment}) dkCmdBufBindUniformBuffer(cb, s, 0, g_ubo.gpu, UBO);
        DkRasterizerState r; dkRasterizerStateDefaults(&r); r.cullMode = DkFace_None; r.provokingVertex = DkProvokingVertex_First; dkCmdBufBindRasterizerState(cb, &r);
        DkMultisampleState m; dkMultisampleStateDefaults(&m); dkCmdBufBindMultisampleState(cb, &m);
        // Gambar lama di ingatan GPU bisa berasal dari memori yang kini dipakai gambar lain.
        pagar(DkBarrier_None, DkInvalidateFlags_Image | DkInvalidateFlags_Shader | DkInvalidateFlags_Descriptors);
    }
    void selesai() { siram(); dkCmdBufReportCounter(cb, DkCounter_Timestamp, g_wkt.gpu + wkt + 16); adaWkt = true; daftar = dkCmdBufFinishList(cb); }
    void pagar(DkBarrier m, uint32_t b) { tunda = std::max(tunda, int(m)); batal |= b; }
    void siram() { if (tunda < 0) return; dkCmdBufBarrier(cb, DkBarrier(tunda), batal); tunda = -1; batal = 0; }
    void potong(const DkScissor &s)
    {
        if (adaGunting && !std::memcmp(&gunting, &s, sizeof s)) return;
        gunting = s; adaGunting = true; dkCmdBufSetScissors(cb, 0, &s, 1);
    }
    void target(Img *c, Img *z)
    {
        const DkImageView *v[1] = {c ? &c->lihat : nullptr}; dkCmdBufBindRenderTargets(cb, v, c ? 1 : 0, z ? &z->lihat : nullptr);
        if (c) c->dipakai = true;
        if (z) z->dipakai = true;
    }
};

// ---- gambar ----
bool siapkanImg(Img &g, uint32_t w, uint32_t h, bool z, bool render, uint32_t lebih = 0)
{
    g.w = w; g.h = h; g.z = z; g.dipakai = false; g.kompres = render && !z && !lebih;
    DkImageLayoutMaker m; dkImageLayoutMakerDefaults(&m, g_dk);
    m.format = z ? DkImageFormat_ZF32 : DkImageFormat_RGBA8_Unorm; m.dimensions[0] = w; m.dimensions[1] = h;
    m.flags = lebih | (render ? DkImageFlags_UsageRender : 0) | (g.kompres ? DkImageFlags_HwCompression : 0) | (z ? 0 : DkImageFlags_Usage2DEngine);
    // deko3d memilih ubin dari 1,5x tinggi, tetapi untuk gambar sampai 8 baris susunannya memakai ubin yang lebih kecil
    // daripada yang dibaca GPU. Beri ubin satu gob supaya keduanya sama (temuan mgr-nx-deko).
    if (!lebih && h <= 8) { m.flags |= DkImageFlags_CustomTileSize; m.tileSize = DkTileSize_OneGob; }
    dkImageLayoutInitialize(&g.tata, &m); return true;
}
void pasangImg(Img &g, const Mem &m, uint32_t awal) { dkImageInitialize(&g.img, &g.tata, m.b, awal); dkImageViewDefaults(&g.lihat, &g.img); }

VkResult buatImage(VkDevice, const VkImageCreateInfo *i, const VkAllocationCallbacks *, VkImage *o)
{
    Img *g = new Img{}; const bool z = i->format == VK_FORMAT_D32_SFLOAT;
    siapkanImg(*g, i->extent.width, i->extent.height, z, i->usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT));
    *o = reinterpret_cast<VkImage>(g); return VK_SUCCESS;
}
// vkCmdClearColorImage dipakai juga untuk tekstur putih 1x1: dengan deko3d menghapus = menggambar, jadi isi lewat salinan.
void buangImage(VkDevice, VkImage g, const VkAllocationCallbacks *) { delete reinterpret_cast<Img *>(g); }
void perluImage(VkDevice, VkImage v, VkMemoryRequirements *r)
{
    const Img *g = reinterpret_cast<Img *>(v);
    *r = {dkImageLayoutGetSize(&g->tata), dkImageLayoutGetAlignment(&g->tata), 1u << (g->kompres || g->z ? M_TARGET : M_GAMBAR)};
}
VkResult pesanMem(VkDevice, const VkMemoryAllocateInfo *i, const VkAllocationCallbacks *, VkDeviceMemory *o)
{
    *o = reinterpret_cast<VkDeviceMemory>(new Mem(memori(uint32_t(i->allocationSize), i->memoryTypeIndex == M_CPU ? DUA : DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image)));
    return VK_SUCCESS;
}
void lepasMem(VkDevice, VkDeviceMemory m, const VkAllocationCallbacks *) { Mem *p = reinterpret_cast<Mem *>(m); dkMemBlockDestroy(p->b); delete p; }
VkResult ikatImage(VkDevice, VkImage g, VkDeviceMemory m, VkDeviceSize a) { pasangImg(*reinterpret_cast<Img *>(g), *reinterpret_cast<Mem *>(m), uint32_t(a)); return VK_SUCCESS; }
VkResult buatView(VkDevice, const VkImageViewCreateInfo *i, const VkAllocationCallbacks *, VkImageView *o)
{
    Img *g = reinterpret_cast<Img *>(i->image); Lihat *l = new Lihat{g, ~0u};
    if (!g->z) {
        if (g_kosong.empty()) { catat("[deko3d] tabel gambar penuh"); std::abort(); }
        l->nomor = g_kosong.back(); g_kosong.pop_back();
        DkImageDescriptor d; dkImageDescriptorInitialize(&d, &g->lihat, false, false); std::memcpy(g_desG.cpu + l->nomor * sizeof d, &d, sizeof d);
    }
    *o = reinterpret_cast<VkImageView>(l); return VK_SUCCESS;
}
void buangView(VkDevice, VkImageView v, const VkAllocationCallbacks *) { Lihat *l = reinterpret_cast<Lihat *>(v); if (l->nomor != ~0u) g_kosong.push_back(l->nomor); delete l; }

// ---- buffer ----
VkResult buatBuffer(VkDevice, const VkBufferCreateInfo *i, const VkAllocationCallbacks *, VkBuffer *o) { *o = reinterpret_cast<VkBuffer>(new Buf{uint32_t(i->size), 0}); return VK_SUCCESS; }
void buangBuffer(VkDevice, VkBuffer b, const VkAllocationCallbacks *) { delete reinterpret_cast<Buf *>(b); }
void perluBuffer(VkDevice, VkBuffer b, VkMemoryRequirements *r) { *r = {reinterpret_cast<Buf *>(b)->n, 256, 1u << M_CPU}; }
VkResult ikatBuffer(VkDevice, VkBuffer b, VkDeviceMemory m, VkDeviceSize a) { reinterpret_cast<Buf *>(b)->gpu = reinterpret_cast<Mem *>(m)->gpu + a; return VK_SUCCESS; }
VkResult petaMem(VkDevice, VkDeviceMemory m, VkDeviceSize a, VkDeviceSize, VkMemoryMapFlags, void **o) { *o = reinterpret_cast<Mem *>(m)->cpu + a; return VK_SUCCESS; }

// ---- objek yang tidak punya padanan: cukup pegangan kosong ----
template <class T> T pegangan() { static int x; return reinterpret_cast<T>(&x); }
VkResult buatPass(VkDevice, const VkRenderPassCreateInfo *, const VkAllocationCallbacks *, VkRenderPass *o) { *o = pegangan<VkRenderPass>(); return VK_SUCCESS; }
VkResult buatModul(VkDevice, const VkShaderModuleCreateInfo *, const VkAllocationCallbacks *, VkShaderModule *o) { *o = pegangan<VkShaderModule>(); return VK_SUCCESS; }
VkResult buatTataSet(VkDevice, const VkDescriptorSetLayoutCreateInfo *, const VkAllocationCallbacks *, VkDescriptorSetLayout *o) { *o = pegangan<VkDescriptorSetLayout>(); return VK_SUCCESS; }
VkResult buatTataPipa(VkDevice, const VkPipelineLayoutCreateInfo *, const VkAllocationCallbacks *, VkPipelineLayout *o) { *o = pegangan<VkPipelineLayout>(); return VK_SUCCESS; }
VkResult buatCache(VkDevice, const VkPipelineCacheCreateInfo *, const VkAllocationCallbacks *, VkPipelineCache *o) { *o = pegangan<VkPipelineCache>(); return VK_SUCCESS; }
VkResult isiCache(VkDevice, VkPipelineCache, size_t *n, void *) { *n = 0; return VK_SUCCESS; }
VkResult buatKolamCmd(VkDevice, const VkCommandPoolCreateInfo *, const VkAllocationCallbacks *, VkCommandPool *o) { *o = pegangan<VkCommandPool>(); return VK_SUCCESS; }
VkResult ulangKolamCmd(VkDevice, VkCommandPool, VkCommandPoolResetFlags) { return VK_SUCCESS; }

VkResult buatBingkai(VkDevice, const VkFramebufferCreateInfo *i, const VkAllocationCallbacks *, VkFramebuffer *o)
{
    auto g = [&](uint32_t n) { return n < i->attachmentCount ? reinterpret_cast<Lihat *>(i->pAttachments[n])->g : nullptr; };
    *o = reinterpret_cast<VkFramebuffer>(new Bingkai{g(0), g(1)}); return VK_SUCCESS;
}
void buangBingkai(VkDevice, VkFramebuffer f, const VkAllocationCallbacks *) { delete reinterpret_cast<Bingkai *>(f); }

// ---- tekstur + sampler ----
VkResult buatSampel(VkDevice, const VkSamplerCreateInfo *i, const VkAllocationCallbacks *, VkSampler *o)
{
    DkSampler s; dkSamplerDefaults(&s);
    s.minFilter = i->minFilter == VK_FILTER_LINEAR ? DkFilter_Linear : DkFilter_Nearest; s.magFilter = i->magFilter == VK_FILTER_LINEAR ? DkFilter_Linear : DkFilter_Nearest;
    auto w = [](VkSamplerAddressMode m) { return m == VK_SAMPLER_ADDRESS_MODE_REPEAT ? DkWrapMode_Repeat : DkWrapMode_ClampToEdge; };
    s.wrapMode[0] = w(i->addressModeU); s.wrapMode[1] = w(i->addressModeV); s.wrapMode[2] = w(i->addressModeW);
    if (g_nSampel == N_SAMPEL) return VK_ERROR_TOO_MANY_OBJECTS;
    DkSamplerDescriptor d; dkSamplerDescriptorInitialize(&d, &s); std::memcpy(g_desS.cpu + g_nSampel * sizeof d, &d, sizeof d);
    *o = reinterpret_cast<VkSampler>(uintptr_t(++g_nSampel)); return VK_SUCCESS;      // pegangan = nomor + 1
}
VkResult buatKolamSet(VkDevice, const VkDescriptorPoolCreateInfo *i, const VkAllocationCallbacks *, VkDescriptorPool *o) { *o = reinterpret_cast<VkDescriptorPool>(new Kolam{std::vector<Set>(i->maxSets), 0}); return VK_SUCCESS; }
VkResult ulangKolamSet(VkDevice, VkDescriptorPool k, VkDescriptorPoolResetFlags) { reinterpret_cast<Kolam *>(k)->n = 0; return VK_SUCCESS; }
VkResult pesanSet(VkDevice, const VkDescriptorSetAllocateInfo *i, VkDescriptorSet *o)
{
    Kolam *k = reinterpret_cast<Kolam *>(i->descriptorPool);
    for (uint32_t n = 0; n < i->descriptorSetCount; ++n) { if (k->n == k->isi.size()) return VK_ERROR_OUT_OF_POOL_MEMORY; o[n] = reinterpret_cast<VkDescriptorSet>(&k->isi[k->n++]); }
    return VK_SUCCESS;
}
void tulisSet(VkDevice, uint32_t n, const VkWriteDescriptorSet *w, uint32_t, const VkCopyDescriptorSet *)
{
    for (; n--; ++w) for (uint32_t i = 0; i < w->descriptorCount; ++i) {
        const VkDescriptorImageInfo &d = w->pImageInfo[i];
        reinterpret_cast<Set *>(w->dstSet)->h[w->dstBinding + i] = dkMakeTextureHandle(reinterpret_cast<Lihat *>(d.imageView)->nomor, uint32_t(reinterpret_cast<uintptr_t>(d.sampler)) - 1);
    }
}

// ---- pipeline ----
// Urutan nilai: TME TFX TCC FGE ATE KALI LILIT_U LILIT_V SPR DARI_RT F_FIX FBA DATE (sama dengan tools/buat_shader_dk.py)
uint32_t kunciFs(const int32_t *a)
{
    int32_t k[13]; std::copy_n(a, 13, k);
    if (!k[0]) k[1] = k[2] = k[6] = k[7] = k[8] = k[9] = 0;
    if (!k[2]) { k[9] = 0; if (k[1] == 3) k[1] = 2; }
    if (k[5] == 0 || k[5] == 4) k[10] = 0;
    static constexpr uint8_t bit[13] = {1, 2, 1, 1, 2, 3, 3, 3, 1, 2, 1, 1, 2};
    uint32_t v = 0, s = 0; for (int i = 0; i < 13; ++i) { v |= uint32_t(k[i]) << s; s += bit[i]; }
    return v;
}
constexpr uint32_t KUNCI_VS = 0x80000000u, KUNCI_SERBA = 0x7FFFFFFFu;
DkBlendFactor faktor(VkBlendFactor f)
{
    switch (f) {
    case VK_BLEND_FACTOR_ZERO: return DkBlendFactor_Zero;
    case VK_BLEND_FACTOR_SRC_ALPHA: return DkBlendFactor_SrcAlpha;
    case VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA: return DkBlendFactor_InvSrcAlpha;
    case VK_BLEND_FACTOR_DST_ALPHA: return DkBlendFactor_DstAlpha;
    case VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA: return DkBlendFactor_InvDstAlpha;
    case VK_BLEND_FACTOR_CONSTANT_ALPHA: return DkBlendFactor_ConstAlpha;
    case VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA: return DkBlendFactor_InvConstAlpha;
    default: return DkBlendFactor_One;
    }
}
VkResult buatPipa(VkDevice, VkPipelineCache, uint32_t n, const VkGraphicsPipelineCreateInfo *g, const VkAllocationCallbacks *, VkPipeline *o)
{
    for (uint32_t i = 0; i < n; ++i, ++g) {
        Pipa *p = new Pipa{}; const VkSpecializationInfo &s = *g->pStages[1].pSpecializationInfo;
        for (uint32_t k = 0; k < s.mapEntryCount; ++k) std::memcpy(&p->nilai[s.pMapEntries[k].constantID], static_cast<const uint8_t *>(s.pData) + s.pMapEntries[k].offset, 4);
        auto f = g_shader.find(kunciFs(p->nilai));
        if (f == g_shader.end()) {
            p->serba = true; f = g_shader.find(KUNCI_SERBA); std::string t; for (int k = 0; k < 13; ++k) t += std::to_string(p->nilai[k]) + " ";
            catat("[deko3d] kombinasi baru, pakai shader serbaguna: %s", t.c_str());      // tambahkan baris ini ke gsdk/kombinasi.txt
        }
        p->s[0] = &g_shader.at(KUNCI_VS | uint32_t(p->nilai[8] != 0)).s; p->s[1] = &f->second.s;
        const VkPipelineColorBlendAttachmentState &b = g->pColorBlendState->pAttachments[0];
        dkColorStateDefaults(&p->warna); dkColorStateSetBlendEnable(&p->warna, 0, b.blendEnable);
        p->tulis.masks = b.colorWriteMask & 15;                                           // bit RGBA sama dengan Vulkan
        // dkCmdBufBindBlendStates 0.5.0 mengisi faktor alfa tujuan dengan faktor warna tujuan, padahal alfa GS harus disimpan
        // apa adanya. Keenam register ditulis langsung (temuan mgr-nx-deko).
        auto kata = [](VkBlendFactor v) { const uint32_t w = faktor(v); return (w & 31) | (w & 32 ? 0xC000u : 0u); };
        p->campur[0] = 1u << 29 | 6u << 16 | 0x781u; p->campur[1] = uint32_t(b.colorBlendOp) + 1; p->campur[2] = kata(b.srcColorBlendFactor); p->campur[3] = kata(b.dstColorBlendFactor);
        p->campur[4] = uint32_t(b.alphaBlendOp) + 1; p->campur[5] = kata(b.srcAlphaBlendFactor); p->campur[6] = kata(b.dstAlphaBlendFactor);
        const VkPipelineDepthStencilStateCreateInfo &d = *g->pDepthStencilState; dkDepthStencilStateDefaults(&p->dalam);
        p->dalam.depthTestEnable = d.depthTestEnable; p->dalam.depthWriteEnable = d.depthWriteEnable; p->dalam.depthCompareOp = DkCompareOp(d.depthCompareOp + 1);
        p->langkah = g->pVertexInputState->pVertexBindingDescriptions[0].stride; o[i] = reinterpret_cast<VkPipeline>(p);
    }
    return VK_SUCCESS;
}

// ---- perintah ----
Cmd &C(VkCommandBuffer c) { return *reinterpret_cast<Cmd *>(c); }
Img &I(VkImage g) { return *reinterpret_cast<Img *>(g); }
VkResult pesanCmd(VkDevice, const VkCommandBufferAllocateInfo *i, VkCommandBuffer *o) { for (uint32_t n = 0; n < i->commandBufferCount; ++n) { Cmd *c = new Cmd; c->buat(); o[n] = reinterpret_cast<VkCommandBuffer>(c); } return VK_SUCCESS; }
VkResult mulaiCmd(VkCommandBuffer c, const VkCommandBufferBeginInfo *) { C(c).mulai(); return VK_SUCCESS; }
VkResult akhirCmd(VkCommandBuffer c) { C(c).selesai(); return VK_SUCCESS; }

// Gambar deko3d tidak punya tata letak: yang tersisa dari perpindahan hanyalah urutan kerja dan pembuangan cache tekstur.
void cmdPagar(VkCommandBuffer v, VkPipelineStageFlags, VkPipelineStageFlags, VkDependencyFlags, uint32_t, const VkMemoryBarrier *, uint32_t, const VkBufferMemoryBarrier *, uint32_t n, const VkImageMemoryBarrier *b)
{
    Cmd &c = C(v);
    for (; n--; ++b) if (b->oldLayout != VK_IMAGE_LAYOUT_UNDEFINED || I(b->image).dipakai) c.pagar(DkBarrier_Full, DkInvalidateFlags_Image);
}
void cmdMuatGambar(VkCommandBuffer v, VkBuffer b, VkImage g, VkImageLayout, uint32_t n, const VkBufferImageCopy *r)
{
    Cmd &c = C(v); Img &i = I(g);
    if (i.dipakai) c.siram();                            // gambar baru belum disentuh siapa pun: unggahan beruntun cukup satu barrier di akhir
    for (i.dipakai = true; n--; ++r) {
        const DkCopyBuf s{reinterpret_cast<Buf *>(b)->gpu + r->bufferOffset, 0, 0};
        const DkImageRect d{uint32_t(r->imageOffset.x), uint32_t(r->imageOffset.y), 0, r->imageExtent.width, r->imageExtent.height, 1}; dkCmdBufCopyBufferToImage(c.cb, &s, &i.lihat, &d, 0);
    }
}
void cmdBacaGambar(VkCommandBuffer v, VkImage g, VkImageLayout, VkBuffer b, uint32_t n, const VkBufferImageCopy *r)
{
    Cmd &c = C(v); c.siram();
    for (; n--; ++r) {
        const DkCopyBuf d{reinterpret_cast<Buf *>(b)->gpu + r->bufferOffset, 0, 0};
        const DkImageRect s{uint32_t(r->imageOffset.x), uint32_t(r->imageOffset.y), 0, r->imageExtent.width, r->imageExtent.height, 1}; dkCmdBufCopyImageToBuffer(c.cb, &I(g).lihat, &s, &d, 0);
    }
    c.pagar(DkBarrier_Full, DkInvalidateFlags_L2Cache);  // CPU membaca setelah pagar: tulisan harus sudah keluar dari cache GPU
}
void cmdSalinGambar(VkCommandBuffer v, VkImage a, VkImageLayout, VkImage b, VkImageLayout, uint32_t n, const VkImageCopy *r)
{
    Cmd &c = C(v); c.siram(); I(b).dipakai = true;
    for (; n--; ++r) {
        const DkImageRect s{uint32_t(r->srcOffset.x), uint32_t(r->srcOffset.y), 0, r->extent.width, r->extent.height, 1}, d{uint32_t(r->dstOffset.x), uint32_t(r->dstOffset.y), 0, r->extent.width, r->extent.height, 1};
        dkCmdBufCopyImage(c.cb, &I(a).lihat, &s, &I(b).lihat, &d, 0);
    }
}
void cmdBlit(VkCommandBuffer v, VkImage a, VkImageLayout, VkImage b, VkImageLayout, uint32_t n, const VkImageBlit *r, VkFilter f)
{
    Cmd &c = C(v); c.siram(); I(b).dipakai = true;
    auto k = [](const VkOffset3D *o) { return DkImageRect{uint32_t(o[0].x), uint32_t(o[0].y), 0, uint32_t(o[1].x - o[0].x), uint32_t(o[1].y - o[0].y), 1}; };
    for (; n--; ++r) { const DkImageRect s = k(r->srcOffsets), d = k(r->dstOffsets); dkCmdBufBlitImage(c.cb, &I(a).lihat, &s, &I(b).lihat, &d, f == VK_FILTER_LINEAR ? DkBlitFlag_FilterLinear : DkBlitFlag_FilterNearest, 0); }
}
void cmdHapusWarna(VkCommandBuffer v, VkImage g, VkImageLayout, const VkClearColorValue *w, uint32_t, const VkImageSubresourceRange *)
{
    Cmd &c = C(v); Img &i = I(g);
    if (i.w == 1 && i.h == 1) {                          // tekstur putih: bukan target gambar
        auto b = [](float f) { return uint32_t(f * 255.0f + 0.5f); };
        const uint32_t x = b(w->float32[0]) | b(w->float32[1]) << 8 | b(w->float32[2]) << 16 | b(w->float32[3]) << 24; c.siram();
        std::memcpy(g_ubo.cpu + UBO, &x, 4); const DkCopyBuf s{g_ubo.gpu + UBO, 0, 0}; const DkImageRect d{0, 0, 0, 1, 1, 1}; dkCmdBufCopyBufferToImage(c.cb, &s, &i.lihat, &d, 0); i.dipakai = true; return;
    }
    c.siram(); c.target(&i, nullptr); c.potong({0, 0, i.w, i.h}); dkCmdBufClearColor(c.cb, 0, DkColorMask_RGBA, w->float32);
}
void cmdHapusDalam(VkCommandBuffer v, VkImage g, VkImageLayout, const VkClearDepthStencilValue *w, uint32_t, const VkImageSubresourceRange *)
{
    Cmd &c = C(v); Img &i = I(g); c.siram(); c.target(nullptr, &i); c.potong({0, 0, i.w, i.h}); dkCmdBufClearDepthStencil(c.cb, true, w->depth, 0, 0);
}
void cmdMulaiPass(VkCommandBuffer v, const VkRenderPassBeginInfo *b, VkSubpassContents) { Cmd &c = C(v); const Bingkai &f = *reinterpret_cast<Bingkai *>(b->framebuffer); c.siram(); c.target(f.c, f.z); }
void cmdAkhirPass(VkCommandBuffer v) { C(v).pagar(DkBarrier_Fragments, DkInvalidateFlags_Image); }   // hasil pass boleh langsung dijadikan tekstur
void cmdPipa(VkCommandBuffer v, VkPipelineBindPoint, VkPipeline q)
{
    static constexpr DkVtxAttribState at[5] = {{0, 0, 0, DkVtxAttribSize_3x32, DkVtxAttribType_Float, 0}, {0, 0, 12, DkVtxAttribSize_3x32, DkVtxAttribType_Float, 0}, {0, 0, 24, DkVtxAttribSize_4x8, DkVtxAttribType_Unorm, 0},
        {0, 0, 28, DkVtxAttribSize_4x8, DkVtxAttribType_Unorm, 0}, {0, 0, 32, DkVtxAttribSize_4x32, DkVtxAttribType_Float, 0}};
    Cmd &c = C(v); const Pipa *p = reinterpret_cast<Pipa *>(q), *l = c.pipa;
    auto beda = [&](auto Pipa::*m) { return !l || std::memcmp(&(l->*m), &(p->*m), sizeof(p->*m)); };
    if (l == p) return;
    if (beda(&Pipa::s)) dkCmdBufBindShaders(c.cb, DkStageFlag_GraphicsMask, p->s, 2);
    if (p->serba) dkCmdBufPushConstants(c.cb, g_ubo.gpu, UBO, 80, sizeof p->nilai, p->nilai);
    if (beda(&Pipa::warna)) dkCmdBufBindColorState(c.cb, &p->warna);
    if (beda(&Pipa::tulis)) dkCmdBufBindColorWriteState(c.cb, &p->tulis);
    if (beda(&Pipa::campur)) dkCmdBufReplayCmds(c.cb, p->campur, 7);
    if (beda(&Pipa::dalam)) dkCmdBufBindDepthStencilState(c.cb, &p->dalam);
    if (beda(&Pipa::langkah)) { const DkVtxBufferState b{p->langkah, 0}; dkCmdBufBindVtxAttribState(c.cb, at, p->langkah >= 48 ? 5 : 4); dkCmdBufBindVtxBufferState(c.cb, &b, 1); }
    c.pipa = p;
}
void cmdSet(VkCommandBuffer v, VkPipelineBindPoint, VkPipelineLayout, uint32_t, uint32_t, const VkDescriptorSet *s, uint32_t, const uint32_t *) { dkCmdBufBindTextures(C(v).cb, DkStage_Fragment, 0, reinterpret_cast<Set *>(*s)->h, 2); }
void cmdDorong(VkCommandBuffer v, VkPipelineLayout, VkShaderStageFlags, uint32_t a, uint32_t n, const void *d) { dkCmdBufPushConstants(C(v).cb, g_ubo.gpu, UBO, a, n, d); }
void cmdTitik(VkCommandBuffer v, uint32_t i, uint32_t, const VkBuffer *b, const VkDeviceSize *a) { const Buf &q = *reinterpret_cast<Buf *>(*b); dkCmdBufBindVtxBuffer(C(v).cb, i, q.gpu + *a, uint32_t(q.n - *a)); }
void cmdIndeks(VkCommandBuffer v, VkBuffer b, VkDeviceSize a, VkIndexType) { dkCmdBufBindIdxBuffer(C(v).cb, DkIdxFormat_Uint16, reinterpret_cast<Buf *>(b)->gpu + a); }
void cmdPandang(VkCommandBuffer v, uint32_t, uint32_t, const VkViewport *p)
{
    const DkViewport d{p->x, p->y, p->width, p->height, p->minDepth, p->maxDepth}; dkCmdBufSetViewports(C(v).cb, 0, &d, 1);
    // deko3d 0.5.0 (rilis di image devkitA64) selalu menganggap +Y klip ke atas; opsi YAxisPointsDown baru ada sesudahnya.
    // gsvk memakai ruang klip Vulkan (+Y ke bawah): skala Y viewport 0 (register 0x281) ditulis ulang menjadi positif.
    const float s = 0.5f * p->height; uint32_t k[2] = {1u << 29 | 1u << 16 | 0x281u}; std::memcpy(&k[1], &s, 4); dkCmdBufReplayCmds(C(v).cb, k, 2);
}
void cmdGunting(VkCommandBuffer v, uint32_t, uint32_t, const VkRect2D *r) { C(v).potong({uint32_t(r->offset.x), uint32_t(r->offset.y), r->extent.width, r->extent.height}); }
void cmdTetapan(VkCommandBuffer v, const float *f) { dkCmdBufSetBlendConst(C(v).cb, f[0], f[1], f[2], f[3]); }
void cmdGambar(VkCommandBuffer v, uint32_t n, uint32_t k, uint32_t a, int32_t t, uint32_t i) { dkCmdBufDrawIndexed(C(v).cb, DkPrimitive_Triangles, n, k, a, t, i); }

// ---- antrean ----
VkResult buatPagar(VkDevice, const VkFenceCreateInfo *, const VkAllocationCallbacks *, VkFence *o) { *o = reinterpret_cast<VkFence>(new Pagar{}); return VK_SUCCESS; }
VkResult tungguPagar(VkDevice, uint32_t n, const VkFence *f, VkBool32, uint64_t) { for (; n--; ++f) if (dkFenceWait(&reinterpret_cast<Pagar *>(*f)->f, -1) != DkResult_Success) return VK_ERROR_DEVICE_LOST; return VK_SUCCESS; }
VkResult ulangPagar(VkDevice, uint32_t, const VkFence *) { return VK_SUCCESS; }
VkResult kirim(VkQueue, uint32_t n, const VkSubmitInfo *s, VkFence f)
{
    for (; n--; ++s) for (uint32_t i = 0; i < s->commandBufferCount; ++i) if (const DkCmdList l = C(s->pCommandBuffers[i]).daftar) dkQueueSubmitCommands(g_q, l);
    if (f) dkQueueSignalFence(g_q, &reinterpret_cast<Pagar *>(f)->f, true);
    dkQueueFlush(g_q); return dkQueueIsInErrorState(g_q) ? VK_ERROR_DEVICE_LOST : VK_SUCCESS;
}
VkResult tungguAlat(VkDevice) { dkQueueWaitIdle(g_q); return VK_SUCCESS; }

void sifatMem(VkPhysicalDevice, VkPhysicalDeviceMemoryProperties *p)
{
    *p = {}; p->memoryTypeCount = 3; p->memoryHeapCount = 1;
    p->memoryTypes[M_TARGET].propertyFlags = p->memoryTypes[M_GAMBAR].propertyFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    p->memoryTypes[M_CPU].propertyFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
}
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL cari(VkDevice, const char *n)
{
    struct Isi { const char *n; PFN_vkVoidFunction f; };
#define F(v, k) {#v, reinterpret_cast<PFN_vkVoidFunction>(static_cast<PFN_##v>(k))}
    static const Isi t[] = {
        F(vkCreateImage, buatImage), F(vkDestroyImage, buangImage), F(vkGetImageMemoryRequirements, perluImage), F(vkAllocateMemory, pesanMem), F(vkFreeMemory, lepasMem), F(vkBindImageMemory, ikatImage),
        F(vkCreateImageView, buatView), F(vkDestroyImageView, buangView), F(vkCreateBuffer, buatBuffer), F(vkDestroyBuffer, buangBuffer), F(vkGetBufferMemoryRequirements, perluBuffer),
        F(vkBindBufferMemory, ikatBuffer), F(vkMapMemory, petaMem), F(vkCreateRenderPass, buatPass), F(vkCreateFramebuffer, buatBingkai), F(vkDestroyFramebuffer, buangBingkai), F(vkCreateShaderModule, buatModul),
        F(vkCreateDescriptorSetLayout, buatTataSet), F(vkCreatePipelineLayout, buatTataPipa), F(vkCreateGraphicsPipelines, buatPipa), F(vkCreateDescriptorPool, buatKolamSet),
        F(vkResetDescriptorPool, ulangKolamSet), F(vkAllocateDescriptorSets, pesanSet), F(vkUpdateDescriptorSets, tulisSet), F(vkCreateSampler, buatSampel), F(vkCmdPipelineBarrier, cmdPagar),
        F(vkCmdCopyBufferToImage, cmdMuatGambar), F(vkCmdCopyImageToBuffer, cmdBacaGambar), F(vkCmdCopyImage, cmdSalinGambar), F(vkCmdBeginRenderPass, cmdMulaiPass), F(vkCmdEndRenderPass, cmdAkhirPass), F(vkCmdBindPipeline, cmdPipa),
        F(vkCmdBindDescriptorSets, cmdSet), F(vkCmdBindVertexBuffers, cmdTitik), F(vkCmdBindIndexBuffer, cmdIndeks), F(vkCmdSetViewport, cmdPandang), F(vkCmdSetScissor, cmdGunting),
        F(vkCmdSetBlendConstants, cmdTetapan), F(vkCmdDrawIndexed, cmdGambar), F(vkCmdBlitImage, cmdBlit), F(vkCmdClearColorImage, cmdHapusWarna), F(vkCmdClearDepthStencilImage, cmdHapusDalam),
        F(vkCmdPushConstants, cmdDorong), F(vkCreatePipelineCache, buatCache), F(vkGetPipelineCacheData, isiCache), F(vkCreateCommandPool, buatKolamCmd), F(vkAllocateCommandBuffers, pesanCmd),
        F(vkBeginCommandBuffer, mulaiCmd), F(vkEndCommandBuffer, akhirCmd), F(vkResetCommandPool, ulangKolamCmd), F(vkQueueSubmit, kirim), F(vkCreateFence, buatPagar), F(vkWaitForFences, tungguPagar),
        F(vkResetFences, ulangPagar), F(vkDeviceWaitIdle, tungguAlat)};
#undef F
    for (const Isi &i : t) if (!std::strcmp(i.n, n)) return i.f;
    return nullptr;
}
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL cariAwal(VkInstance, const char *n)
{
    return std::strcmp(n, "vkGetPhysicalDeviceMemoryProperties") ? nullptr : reinterpret_cast<PFN_vkVoidFunction>(static_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(sifatMem));
}

bool muatShader()
{
    uint32_t n; if (std::memcmp(gsdk_arsip, "KDK1", 4)) { catat("[deko3d] arsip shader rusak"); return false; }
    std::memcpy(&n, gsdk_arsip + 4, 4); const uint32_t besar = uint32_t(gsdk_arsip_akhir - gsdk_arsip);
    const Mem k = memori(besar + DK_SHADER_CODE_UNUSABLE_SIZE, DUA | DkMemBlockFlags_Code); std::memcpy(k.cpu, gsdk_arsip, besar);
    g_shader.reserve(n);
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t e[3]; std::memcpy(e, gsdk_arsip + 8 + i * 12, 12); DkShaderMaker m; dkShaderMakerDefaults(&m, k.b, e[1]); Shader &s = g_shader[e[0]]; dkShaderInitialize(&s.s, &m);
        if (!dkShaderIsValid(&s.s)) { catat("[deko3d] shader %08x tidak sah", e[0]); return false; }
    }
    if (!g_shader.count(KUNCI_SERBA) || !g_shader.count(KUNCI_VS) || !g_shader.count(KUNCI_VS | 1)) { catat("[deko3d] arsip shader tidak lengkap"); return false; }
    catat("[deko3d] siap: %u shader, %u KB", n, besar >> 10); return true;
}

// ---- layar ----
uint32_t g_fps = 0;
struct Layar final : GsvkLayar {
    static constexpr uint32_t N = 3;
    Mem mem{}; Img gbr[N]{}; DkSwapchain rantai = nullptr; uint32_t w = 0, h = 0; Cmd cmd[N]; DkFence pagar[N]{}; bool jalan[N]{}; uint32_t ke = 0; int kini = -1;
    void buang() { dkQueueWaitIdle(g_q); dkSwapchainDestroy(rantai); dkMemBlockDestroy(mem.b); rantai = nullptr; }
    bool siap()
    {
        uint32_t a = 1280, b = 720; if (g_atur.ukuran) g_atur.ukuran(a, b);
        if (rantai && a == w && b == h) return true;
        if (rantai) buang();
        w = a; h = b; uint32_t pos[N], n = 0;
        for (uint32_t i = 0; i < N; ++i) {
            siapkanImg(gbr[i], w, h, false, true, DkImageFlags_UsagePresent); const uint32_t r = dkImageLayoutGetAlignment(&gbr[i].tata);
            n = (n + r - 1) / r * r; pos[i] = n; n += uint32_t(dkImageLayoutGetSize(&gbr[i].tata));
        }
        mem = memori(n, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image); const DkImage *p[N];
        for (uint32_t i = 0; i < N; ++i) { pasangImg(gbr[i], mem, pos[i]); p[i] = &gbr[i].img; }
        DkSwapchainMaker m; dkSwapchainMakerDefaults(&m, g_dk, g_atur.jendela, p, N); rantai = dkSwapchainCreate(&m);
        if (!rantai) { catat("[deko3d] layar %ux%u gagal", w, h); return false; }
        dkSwapchainSetSwapInterval(rantai, 1);
        for (Cmd &c : cmd) if (!c.cb) c.buat();
        catat("[deko3d] layar %ux%u", w, h); return true;
    }
    bool mulai(VkCommandBuffer &c, VkImage &g, VkExtent2D &l, uint64_t) override
    {
        if (!siap()) return false;
        kini = dkQueueAcquireImage(g_q, rantai); ke = (ke + 1) % N;
        if (jalan[ke]) dkFenceWait(&pagar[ke], -1);
        cmd[ke].mulai(); gbr[kini].dipakai = true;
        c = reinterpret_cast<VkCommandBuffer>(&cmd[ke]); g = reinterpret_cast<VkImage>(&gbr[kini]); l = {w, h}; return true;
    }
    void selesai() override
    {
        hitung(); if (g_atur.fps) angka(cmd[ke], gbr[kini]);
        cmd[ke].selesai(); dkQueueSubmitCommands(g_q, cmd[ke].daftar); dkQueueSignalFence(g_q, &pagar[ke], false); jalan[ke] = true;
        dkQueuePresentImage(g_q, rantai, kini);          // sekaligus mengirim semuanya ke GPU
    }
    std::chrono::steady_clock::time_point lalu{}; uint32_t nFrame = 0;
    void hitung()
    {
        const auto t = std::chrono::steady_clock::now(); const double d = std::chrono::duration<double>(t - lalu).count(); ++nFrame;
        if (d < 0.5) return;
        if (d < 5) g_fps = uint32_t(nFrame / d + 0.5);
        lalu = t; nFrame = 0;
    }
    void angka(Cmd &c, Img &g)                           // angka 3x5 dari kotak yang dihapus berwarna; tanpa shader tambahan
    {
        static constexpr uint16_t huruf[10] = {0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF};
        const uint32_t s = std::max(2u, h / 240), x0 = 4 * s, y0 = 4 * s; const std::string t = std::to_string(std::min(g_fps, 999u));
        static constexpr float latar[4] = {0, 0, 0, 1}, terang[4] = {0.2f, 1, 0.2f, 1};
        auto kotak = [&](uint32_t x, uint32_t y, uint32_t l, uint32_t n, const float *w4) { c.potong({x, y, l, n}); dkCmdBufClearColor(c.cb, 0, DkColorMask_RGBA, w4); };
        c.pagar(DkBarrier_Full, DkInvalidateFlags_Image); c.siram(); c.target(&g, nullptr); kotak(x0 - s, y0 - s, uint32_t(t.size()) * 4 * s + s, 7 * s, latar);
        for (size_t i = 0; i < t.size(); ++i) for (uint32_t y = 0; y < 5; ++y) for (uint32_t x = 0; x < 3; ++x) {
            auto isi = [&](uint32_t k) { return k < 3 && (huruf[t[i] - '0'] >> (14 - y * 3 - k) & 1); };
            if (!isi(x)) continue;
            uint32_t l = 1; while (isi(x + l)) ++l;
            kotak(x0 + (uint32_t(i) * 4 + x) * s, y0 + y * s, l * s, s, terang); x += l;
        }
    }
} g_layar;
}

uint32_t gsdk_fps() { return g_fps; }
double gsdk_detikGpu() { return g_detikGpu; }
bool gsdk_mulai(const GsdkAtur &k, GsvkAlat &a, GsvkLayar *&l)
{
    g_atur = k; DkDeviceMaker d; dkDeviceMakerDefaults(&d); d.cbDebug = salahDk;
    d.flags = DkDeviceFlags_DepthZeroToOne | DkDeviceFlags_OriginUpperLeft;      // arah Y diurus cmdPandang
    g_dk = dkDeviceCreate(&d); if (!g_dk) { catat("[deko3d] alat gagal dibuat"); return false; }
    DkQueueMaker q; dkQueueMakerDefaults(&q, g_dk); q.flags = DkQueueFlags_Graphics | DkQueueFlags_DisableZcull; q.commandMemorySize = 1u << 20; q.flushThreshold = 128u << 10; q.perWarpScratchMemorySize = 0x1000;
    g_q = dkQueueCreate(&q); if (!g_q) { catat("[deko3d] antrean gagal dibuat"); return false; }
    g_ubo = memori(UBO * 2, DUA); std::memset(g_ubo.cpu, 0, UBO * 2); g_desG = memori(N_GAMBAR * sizeof(DkImageDescriptor), DUA); g_desS = memori(N_SAMPEL * sizeof(DkSamplerDescriptor), DUA); g_wkt = memori(32 * 32, DUA); std::memset(g_wkt.cpu, 0, g_wkt.n);
    std::memset(g_desG.cpu, 0, g_desG.n); std::memset(g_desS.cpu, 0, g_desS.n);
    for (uint32_t i = N_GAMBAR; i--;) g_kosong.push_back(i);
    if (!muatShader()) return false;
    a = {}; a.instance = pegangan<VkInstance>(); a.fisik = pegangan<VkPhysicalDevice>(); a.alat = pegangan<VkDevice>(); a.antre = pegangan<VkQueue>(); a.gipa = cariAwal; a.gdpa = cari; l = &g_layar;
    return true;
}
