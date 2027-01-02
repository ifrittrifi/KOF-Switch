// Tiruan deko3d di atas Vulkan (SwiftShader), HANYA untuk simulasi PC: menjalankan gsdk.cpp yang sama persis dengan di Switch.
// Sekalian memeriksa urutan kerja: gambar yang dibaca tanpa barrier sesudah ditulis dilaporkan sebagai "[tiruan] kurang barrier".
// Bug alfa tujuan dkCmdBufBindBlendStates 0.5.0 tidak ditiru karena gsdk tidak memakai fungsi itu.
#include <deko3d.h>
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>
void (*g_dkTampil)(const uint8_t *rgba, uint32_t w, uint32_t h);

namespace dk::detail { struct Device {}; }
namespace {
[[noreturn]] void gagal(const char *t, int k = 0) { std::fprintf(stderr, "[tiruan] GAGAL: %s %d\n", t, k); std::abort(); }
void lapor(const char *t) { static std::set<std::string> s; if (s.insert(t).second) std::fprintf(stderr, "[tiruan] kurang barrier: %s\n", t); }
#define OK(x) do { VkResult r_ = (x); if (r_) gagal(#x, r_); } while (0)
#define PERLU(x) do { if (!(x)) gagal(#x); } while (0)
#define FI(X) X(vkEnumeratePhysicalDevices) X(vkCreateDevice) X(vkGetPhysicalDeviceMemoryProperties) X(vkGetDeviceProcAddr)
#define FD(X) X(vkGetDeviceQueue) X(vkCreateCommandPool) X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkQueueSubmit) X(vkQueueWaitIdle) X(vkCreateImage) X(vkDestroyImage) \
    X(vkGetImageMemoryRequirements) X(vkAllocateMemory) X(vkFreeMemory) X(vkBindImageMemory) X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory) X(vkMapMemory) \
    X(vkCreateShaderModule) X(vkCreateSampler) X(vkCreateDescriptorSetLayout) X(vkCreatePipelineLayout) X(vkCreateDescriptorPool) X(vkResetDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) \
    X(vkCreateRenderPass) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) X(vkCreateGraphicsPipelines) X(vkCmdPipelineBarrier) X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) \
    X(vkCmdBindVertexBuffers) X(vkCmdBindIndexBuffer) X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdSetBlendConstants) X(vkCmdDrawIndexed) X(vkCmdClearAttachments) X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdCopyImage) X(vkCmdBlitImage)
#define X(n) PFN_##n n;
FI(X) FD(X)
#undef X
VkPhysicalDevice fis; VkDevice dev; VkQueue an; VkCommandPool kolam; VkDescriptorSetLayout ts[2]; VkPipelineLayout tp; VkRenderPass pas[3];
uint32_t tJenis(uint32_t bit, VkMemoryPropertyFlags m) { VkPhysicalDeviceMemoryProperties p; vkGetPhysicalDeviceMemoryProperties(fis, &p); for (uint32_t i = 0; i < p.memoryTypeCount; ++i) if ((bit >> i & 1) && (p.memoryTypes[i].propertyFlags & m) == m) return i; gagal("jenis memori"); }
VkCommandBuffer cmdBaru() { VkCommandBuffer c; VkCommandBufferAllocateInfo a{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, kolam, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1}; OK(vkAllocateCommandBuffers(dev, &a, &c)); return c; }
void mulaiVk(VkCommandBuffer c) { VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; OK(vkBeginCommandBuffer(c, &b)); }
void kirimVk(VkCommandBuffer c) { VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO}; s.commandBufferCount = 1; s.pCommandBuffers = &c; OK(vkQueueSubmit(an, 1, &s, VK_NULL_HANDLE)); }
struct BufVk { VkBuffer b; VkDeviceMemory m; uint8_t *p; };
BufVk bufBaru(VkDeviceSize n, VkBufferUsageFlags u)
{
    BufVk o; VkBufferCreateInfo i{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; i.size = n; i.usage = u; OK(vkCreateBuffer(dev, &i, nullptr, &o.b)); VkMemoryRequirements r; vkGetBufferMemoryRequirements(dev, o.b, &r);
    VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, tJenis(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    OK(vkAllocateMemory(dev, &a, nullptr, &o.m)); OK(vkBindBufferMemory(dev, o.b, o.m, 0)); OK(vkMapMemory(dev, o.m, 0, VK_WHOLE_SIZE, 0, (void **)&o.p)); return o;
}
// isi struktur buram
struct Tata { uint32_t w, h, tanda; bool z; };
struct Nyata { VkImage i; VkImageView v; VkDeviceMemory m; uint32_t w, h; bool z; uint8_t render = 0, salin = 0, cache = 0; };
struct Gbr { Tata t; Nyata *n; }; static_assert(sizeof(Gbr) <= sizeof(DkImage));
struct Shd { VkShaderModule m; uint32_t fs; };
struct DesG { Nyata *n; }; struct DesS { VkSampler s; };
template <class T, class U> T &B(U *p) { return *reinterpret_cast<T *>(p); }
template <class T, class U> const T &B(const U *p) { return *reinterpret_cast<const T *>(p); }
const Gbr &G(const DkImageView *v) { PERLU(v && v->pImage); return B<Gbr>(v->pImage); }
std::set<Nyata *> kotor; std::vector<Nyata *> baru;
std::map<DkGpuAddr, DkMemBlock> blok; std::map<std::pair<Nyata *, Nyata *>, VkFramebuffer> fb; std::map<std::vector<uint8_t>, VkPipeline> pipa; uint8_t ubo[256];
}
namespace dk::detail {
struct MemBlock { uint32_t n, tanda; BufVk b; DkGpuAddr a; std::map<uint32_t, std::pair<uint32_t, Nyata *>> isi; };
struct CmdBuf {
    DkCmdBufMaker m; VkCommandBuffer c; bool rekam = false, mem = false, pass = false; VkDescriptorPool kd; BufVk u; uint32_t nu = 0;
    Nyata *rc = nullptr, *rz = nullptr; DkScissor sc{}; DkViewport vp{}; const DkShader *s[2]{}; DkRasterizerState rs{}; DkColorState cs{}; uint32_t mask = 15, campur[6]{}; DkDepthStencilState ds{}; std::vector<DkVtxAttribState> at; DkVtxBufferState vb{};
    DkGpuAddr vtx = 0, idx = 0, desG = 0, desS = 0, uboA = 0; uint32_t nG = 0, nS = 0; DkResHandle h[2]{}; float bc[4]{}, skalaY = 0;
    std::vector<std::function<void()>> jejak;            // pemeriksaan barrier dijalankan menurut urutan kirim, bukan urutan rekam
};
struct Queue {}; struct Swapchain { std::vector<const DkImage *> g; uint32_t ke = 0; BufVk b; VkCommandBuffer c; };
}
using namespace dk::detail;
namespace {
std::pair<MemBlock *, VkDeviceSize> cariA(DkGpuAddr a) { auto i = blok.upper_bound(a); PERLU(i != blok.begin()); --i; PERLU(a < i->first + i->second->n); return {i->second, a - i->first}; }
void R(DkCmdBuf c) { PERLU(c->mem); if (!c->rekam) { mulaiVk(c->c); c->rekam = true; c->nu = 0; vkResetDescriptorPool(dev, c->kd, 0); } }
void akhirPass(DkCmdBuf c) { R(c); if (c->pass) { vkCmdEndRenderPass(c->c); c->pass = false; } }
void baca(Nyata *n, bool tekstur, const char *t) { if (n->render || n->salin || (tekstur && n->cache)) lapor(t); }
void tulis(Nyata *n, bool salin, const char *t) { if (salin ? n->render : n->salin) lapor(t); (salin ? n->salin : n->render) = 1; n->cache = 1; kotor.insert(n); }
void mulaiPass(DkCmdBuf c)
{
    R(c); if (c->pass) return; PERLU(c->rc || c->rz); auto &f = fb[{c->rc, c->rz}];
    const int k = c->rc ? c->rz ? 1 : 0 : 2; const Nyata *a = c->rc ? c->rc : c->rz; const uint32_t w = c->rc && c->rz ? std::min(c->rc->w, c->rz->w) : a->w, h = c->rc && c->rz ? std::min(c->rc->h, c->rz->h) : a->h;
    if (!f) { VkImageView v[2]; uint32_t n = 0; if (c->rc) v[n++] = c->rc->v; if (c->rz) v[n++] = c->rz->v; VkFramebufferCreateInfo i{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO}; i.renderPass = pas[k]; i.attachmentCount = n; i.pAttachments = v; i.width = w; i.height = h; i.layers = 1; OK(vkCreateFramebuffer(dev, &i, nullptr, &f)); }
    VkRenderPassBeginInfo b{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO}; b.renderPass = pas[k]; b.framebuffer = f; b.renderArea.extent = {w, h}; vkCmdBeginRenderPass(c->c, &b, VK_SUBPASS_CONTENTS_INLINE); c->pass = true;
    if (c->rc) c->jejak.push_back([n = c->rc] { tulis(n, false, "menggambar ke hasil salinan"); });
    if (c->rz) c->jejak.push_back([n = c->rz] { tulis(n, false, "menggambar ke hasil salinan (kedalaman)"); });
}
void sepagar(VkCommandBuffer c) { VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT}; vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &b, 0, nullptr, 0, nullptr); }
VkBlendFactor faktor(uint32_t f) { switch (f) { case 1: return VK_BLEND_FACTOR_ZERO; case 2: return VK_BLEND_FACTOR_ONE; case 5: return VK_BLEND_FACTOR_SRC_ALPHA; case 6: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; case 7: return VK_BLEND_FACTOR_DST_ALPHA; case 8: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA; case 0xC003: return VK_BLEND_FACTOR_CONSTANT_ALPHA; case 0xC004: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA; } gagal("faktor blend", int(f)); }
template <class T> void tempel(std::vector<uint8_t> &v, const T &x) { const uint8_t *p = reinterpret_cast<const uint8_t *>(&x); v.insert(v.end(), p, p + sizeof x); }
VkPipeline pipaVk(DkCmdBuf c)
{
    const Shd &v = B<Shd>(c->s[0]), &f = B<Shd>(c->s[1]); std::vector<uint8_t> k; const int ps = c->rz ? 1 : 0;
    tempel(k, v.m); tempel(k, f.m); tempel(k, ps); tempel(k, c->rs); tempel(k, c->cs); tempel(k, c->mask); tempel(k, c->campur); tempel(k, c->ds); tempel(k, c->vb); for (auto &a : c->at) tempel(k, a);
    VkPipeline &o = pipa[k]; if (o) return o;
    VkPipelineShaderStageCreateInfo st[2]{}; for (int i = 0; i < 2; ++i) { st[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO; st[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT; st[i].module = i ? f.m : v.m; st[i].pName = "main"; } PERLU(!v.fs && f.fs);
    const VkVertexInputBindingDescription vb{0, c->vb.stride, VK_VERTEX_INPUT_RATE_VERTEX}; std::vector<VkVertexInputAttributeDescription> va;
    for (uint32_t i = 0; i < c->at.size(); ++i) { const auto &a = c->at[i]; VkFormat q = a.type == DkVtxAttribType_Unorm && a.size == DkVtxAttribSize_4x8 ? VK_FORMAT_R8G8B8A8_UNORM : a.size == DkVtxAttribSize_3x32 ? VK_FORMAT_R32G32B32_SFLOAT : VK_FORMAT_R32G32B32A32_SFLOAT; va.push_back({i, a.bufferId, q, a.offset}); }
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO}; vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &vb; vi.vertexAttributeDescriptionCount = uint32_t(va.size()); vi.pVertexAttributeDescriptions = va.data();
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO}; ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO}; vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO}; rs.lineWidth = 1; PERLU(c->rs.cullMode == DkFace_None && c->rs.provokingVertex == DkProvokingVertex_First && !c->rs.depthClampEnable && c->rs.rasterizerEnable);
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO}; ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO}; ds.depthTestEnable = c->ds.depthTestEnable; ds.depthWriteEnable = c->ds.depthWriteEnable; ds.depthCompareOp = VkCompareOp(c->ds.depthCompareOp - 1); PERLU(!c->ds.stencilTestEnable);
    VkPipelineColorBlendAttachmentState ba{}; ba.blendEnable = c->cs.blendEnableMask & 1; ba.colorWriteMask = c->mask & 15; ba.colorBlendOp = VkBlendOp(c->campur[0] - 1); ba.srcColorBlendFactor = faktor(c->campur[1]); ba.dstColorBlendFactor = faktor(c->campur[2]); ba.alphaBlendOp = VkBlendOp(c->campur[3] - 1); ba.srcAlphaBlendFactor = faktor(c->campur[4]); ba.dstAlphaBlendFactor = faktor(c->campur[5]);
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO}; cb.attachmentCount = 1; cb.pAttachments = &ba; const VkDynamicState dn[3] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS}; VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO}; dy.dynamicStateCount = 3; dy.pDynamicStates = dn;
    VkGraphicsPipelineCreateInfo g{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO}; g.stageCount = 2; g.pStages = st; g.pVertexInputState = &vi; g.pInputAssemblyState = &ia; g.pViewportState = &vp; g.pRasterizationState = &rs; g.pMultisampleState = &ms; g.pDepthStencilState = &ds; g.pColorBlendState = &cb; g.pDynamicState = &dy; g.layout = tp; g.renderPass = pas[ps];
    OK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &g, nullptr, &o)); return o;
}
void batas(const DkImageRect *r, const Gbr &g) { PERLU(r->width && r->height && r->depth == 1 && !r->z && r->x + r->width <= g.t.w && r->y + r->height <= g.t.h); }
const VkImageSubresourceLayers lw{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
}
extern "C" {
DkDevice dkDeviceCreate(DkDeviceMaker const *m)
{
    PERLU(m->flags == (DkDeviceFlags_DepthZeroToOne | DkDeviceFlags_OriginUpperLeft));
    void *l = dlopen("libvulkan.so.1", RTLD_NOW); PERLU(l); auto gipa = (PFN_vkGetInstanceProcAddr)dlsym(l, "vkGetInstanceProcAddr"); auto ci = (PFN_vkCreateInstance)gipa(nullptr, "vkCreateInstance");
    VkInstance ins; VkApplicationInfo ap{VK_STRUCTURE_TYPE_APPLICATION_INFO}; ap.apiVersion = VK_API_VERSION_1_1; const char *lap = "VK_LAYER_KHRONOS_validation"; VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ic.pApplicationInfo = &ap; if (std::getenv("KOF_VALIDASI")) { ic.enabledLayerCount = 1; ic.ppEnabledLayerNames = &lap; } OK(ci(&ic, nullptr, &ins));
#define X(n) n = (PFN_##n)gipa(ins, #n); PERLU(n);
    FI(X)
#undef X
    uint32_t n = 1; vkEnumeratePhysicalDevices(ins, &n, &fis); PERLU(n); float p = 1; VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; q.queueCount = 1; q.pQueuePriorities = &p; VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; dc.queueCreateInfoCount = 1; dc.pQueueCreateInfos = &q; OK(vkCreateDevice(fis, &dc, nullptr, &dev));
#define X(n) n = (PFN_##n)vkGetDeviceProcAddr(dev, #n); PERLU(n);
    FD(X)
#undef X
    vkGetDeviceQueue(dev, 0, 0, &an); VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; pc.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; OK(vkCreateCommandPool(dev, &pc, nullptr, &kolam));
    const VkDescriptorSetLayoutBinding a{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, b[2] = {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    VkDescriptorSetLayoutCreateInfo si{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO}; si.bindingCount = 1; si.pBindings = &a; OK(vkCreateDescriptorSetLayout(dev, &si, nullptr, &ts[0])); si.bindingCount = 2; si.pBindings = b; OK(vkCreateDescriptorSetLayout(dev, &si, nullptr, &ts[1]));
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; pl.setLayoutCount = 2; pl.pSetLayouts = ts; OK(vkCreatePipelineLayout(dev, &pl, nullptr, &tp));
    for (int k = 0; k < 3; ++k) {
        VkAttachmentDescription at[2]{}; uint32_t m2 = 0; for (int j = 0; j < 2; ++j) { if (j ? k == 0 : k == 2) continue; auto &x = at[m2++]; x.format = j ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM; x.samples = VK_SAMPLE_COUNT_1_BIT; x.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; x.storeOp = VK_ATTACHMENT_STORE_OP_STORE; x.initialLayout = x.finalLayout = VK_IMAGE_LAYOUT_GENERAL; }
        const VkAttachmentReference c{0, VK_IMAGE_LAYOUT_GENERAL}, d{k == 2 ? 0u : 1u, VK_IMAGE_LAYOUT_GENERAL}; VkSubpassDescription su{}; su.colorAttachmentCount = k == 2 ? 0 : 1; su.pColorAttachments = &c; su.pDepthStencilAttachment = k ? &d : nullptr;
        VkRenderPassCreateInfo i{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO}; i.attachmentCount = m2; i.pAttachments = at; i.subpassCount = 1; i.pSubpasses = &su; OK(vkCreateRenderPass(dev, &i, nullptr, &pas[k]));
    }
    return new Device;
}
DkMemBlock dkMemBlockCreate(DkMemBlockMaker const *m)
{
    static DkGpuAddr nanti = 0x100000000; PERLU(m->size && !(m->size & 4095)); auto *b = new MemBlock{m->size, m->flags, {}, nanti, {}}; nanti += m->size + 0x10000; nanti &= ~DkGpuAddr(0xFFFF); nanti += 0x10000;
    if (!(m->flags & DkMemBlockFlags_Image)) b->b = bufBaru(m->size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    blok[b->a] = b; return b;
}
static void buangNyata(Nyata *n) { OK(vkQueueWaitIdle(an)); for (auto i = fb.begin(); i != fb.end();) if (i->first.first == n || i->first.second == n) { vkDestroyFramebuffer(dev, i->second, nullptr); i = fb.erase(i); } else ++i; kotor.erase(n); std::erase(baru, n); vkDestroyImageView(dev, n->v, nullptr); vkDestroyImage(dev, n->i, nullptr); vkFreeMemory(dev, n->m, nullptr); delete n; }
void dkMemBlockDestroy(DkMemBlock b) { OK(vkQueueWaitIdle(an)); for (auto &i : b->isi) buangNyata(i.second.second); if (b->b.b) { vkDestroyBuffer(dev, b->b.b, nullptr); vkFreeMemory(dev, b->b.m, nullptr); } blok.erase(b->a); delete b; }
void *dkMemBlockGetCpuAddr(DkMemBlock b) { PERLU(b->tanda & DkMemBlockFlags_CpuAccessMask); return b->b.p; }
DkGpuAddr dkMemBlockGetGpuAddr(DkMemBlock b) { return b->a; }

DkCmdBuf dkCmdBufCreate(DkCmdBufMaker const *m)
{
    auto *c = new CmdBuf; c->m = *m; c->c = cmdBaru(); c->u = bufBaru(4u << 20, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    const VkDescriptorPoolSize z[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 32768}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 16384}}; VkDescriptorPoolCreateInfo i{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO}; i.maxSets = 32768; i.poolSizeCount = 2; i.pPoolSizes = z; OK(vkCreateDescriptorPool(dev, &i, nullptr, &c->kd)); return c;
}
void dkCmdBufAddMemory(DkCmdBuf c, DkMemBlock m, uint32_t a, uint32_t n) { PERLU(a + n <= m->n); c->mem = true; }
void dkCmdBufClear(DkCmdBuf c) { PERLU(!c->rekam); auto simpan = *c; *c = CmdBuf{}; c->m = simpan.m; c->c = simpan.c; c->kd = simpan.kd; c->u = simpan.u; }
DkCmdList dkCmdBufFinishList(DkCmdBuf c) { akhirPass(c); OK(vkEndCommandBuffer(c->c)); c->rekam = false; return DkCmdList(c); }
void dkCmdBufReportCounter(DkCmdBuf, DkCounter, DkGpuAddr a) { PERLU(!(a & 15)); }        // waktu GPU tidak ditiru
void dkCmdBufBarrier(DkCmdBuf c, DkBarrier m, uint32_t b)
{
    akhirPass(c); if (m >= DkBarrier_Fragments) sepagar(c->c);
    c->jejak.push_back([m, b] { for (auto i = kotor.begin(); i != kotor.end();) { Nyata *n = *i; if (m >= DkBarrier_Fragments) n->render = 0; if (m == DkBarrier_Full) n->salin = 0; if (b & DkInvalidateFlags_Image && !n->render && !n->salin) n->cache = 0; if (!n->render && !n->salin && !n->cache) i = kotor.erase(i); else ++i; } });
}
void dkCmdBufBindImageDescriptorSet(DkCmdBuf c, DkGpuAddr a, uint32_t n) { PERLU(!(a & 31)); c->desG = a; c->nG = n; }
void dkCmdBufBindSamplerDescriptorSet(DkCmdBuf c, DkGpuAddr a, uint32_t n) { PERLU(!(a & 31)); c->desS = a; c->nS = n; }
void dkCmdBufBindUniformBuffers(DkCmdBuf c, DkStage, uint32_t i, DkBufExtents const *b, uint32_t n) { PERLU(!i && n == 1 && !(b->addr & 255) && b->size == 256); c->uboA = b->addr; }
void dkCmdBufPushConstants(DkCmdBuf c, DkGpuAddr a, uint32_t n, uint32_t o, uint32_t k, const void *d) { PERLU(a == c->uboA && n == 256 && o + k <= n && !(o & 3) && !(k & 3)); std::memcpy(ubo + o, d, k); }
void dkCmdBufBindTextures(DkCmdBuf c, DkStage s, uint32_t i, DkResHandle const *h, uint32_t n) { PERLU(s == DkStage_Fragment && !i && n == 2); std::memcpy(c->h, h, 8); }
void dkCmdBufBindRasterizerState(DkCmdBuf c, DkRasterizerState const *s) { c->rs = *s; }
void dkCmdBufBindMultisampleState(DkCmdBuf, DkMultisampleState const *) {}
void dkCmdBufBindColorState(DkCmdBuf c, DkColorState const *s) { c->cs = *s; }
void dkCmdBufBindColorWriteState(DkCmdBuf c, DkColorWriteState const *s) { c->mask = s->masks; }
void dkCmdBufBindDepthStencilState(DkCmdBuf c, DkDepthStencilState const *s) { c->ds = *s; }
void dkCmdBufReplayCmds(DkCmdBuf c, const uint32_t *w, uint32_t n) {
    if (n == 2 && w[0] == (1u << 29 | 1u << 16 | 0x281u)) { std::memcpy(&c->skalaY, w + 1, 4); return; }
    PERLU(n == 7 && w[0] == (1u << 29 | 6u << 16 | 0x781u)); std::memcpy(c->campur, w + 1, 24); }
void dkCmdBufBindVtxAttribState(DkCmdBuf c, DkVtxAttribState const *a, uint32_t n) { c->at.assign(a, a + n); }
void dkCmdBufBindVtxBufferState(DkCmdBuf c, DkVtxBufferState const *b, uint32_t n) { PERLU(n == 1); c->vb = *b; }
void dkCmdBufBindVtxBuffers(DkCmdBuf c, uint32_t i, DkBufExtents const *b, uint32_t n) { PERLU(!i && n == 1); c->vtx = b->addr; }
void dkCmdBufBindIdxBuffer(DkCmdBuf c, DkIdxFormat f, DkGpuAddr a) { PERLU(f == DkIdxFormat_Uint16); c->idx = a; }
void dkCmdBufBindShaders(DkCmdBuf c, uint32_t m, DkShader const *const *s, uint32_t n) { PERLU(m == DkStageFlag_GraphicsMask && n == 2); c->s[0] = s[0]; c->s[1] = s[1]; }
void dkCmdBufSetViewports(DkCmdBuf c, uint32_t, DkViewport const *v, uint32_t) { c->vp = *v; c->skalaY = -0.5f * v->height; }      // perilaku 0.5.0: +Y klip ke atas
void dkCmdBufSetScissors(DkCmdBuf c, uint32_t, DkScissor const *s, uint32_t) { c->sc = *s; }
void dkCmdBufSetBlendConst(DkCmdBuf c, float r, float g, float b, float a) { const float x[4] = {r, g, b, a}; std::memcpy(c->bc, x, 16); }
void dkCmdBufBindRenderTargets(DkCmdBuf c, DkImageView const *const *v, uint32_t n, DkImageView const *z)
{
    akhirPass(c); c->rc = n ? G(v[0]).n : nullptr; c->rz = z ? G(z).n : nullptr; PERLU(!c->rc || (!c->rc->z && G(v[0]).t.tanda & DkImageFlags_UsageRender)); PERLU(!c->rz || (c->rz->z && G(z).t.tanda & DkImageFlags_UsageRender));
}
static void hapusVk(DkCmdBuf c, bool z, const VkClearValue &v)
{
    mulaiPass(c); const Nyata *n = z ? c->rz : c->rc; PERLU(n); const uint32_t x1 = std::min(c->sc.x + c->sc.width, n->w), y1 = std::min(c->sc.y + c->sc.height, n->h); if (c->sc.x >= x1 || c->sc.y >= y1) return;
    const VkClearAttachment a{z ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT), 0, v}; const VkClearRect r{{{int32_t(c->sc.x), int32_t(c->sc.y)}, {x1 - c->sc.x, y1 - c->sc.y}}, 0, 1}; vkCmdClearAttachments(c->c, 1, &a, 1, &r);
}
void dkCmdBufClearColor(DkCmdBuf c, uint32_t i, uint32_t m, const void *d) { PERLU(!i && m == 15); VkClearValue v; std::memcpy(&v, d, 16); hapusVk(c, false, v); }
void dkCmdBufClearDepthStencil(DkCmdBuf c, bool z, float d, uint8_t m, uint8_t) { PERLU(z && !m); VkClearValue v{}; v.depthStencil.depth = d; hapusVk(c, true, v); }
void dkCmdBufDrawIndexed(DkCmdBuf c, DkPrimitive p, uint32_t n, uint32_t k, uint32_t a, int32_t t, uint32_t i)
{
    PERLU(p == DkPrimitive_Triangles && c->s[0] && c->uboA && c->desG && c->desS); mulaiPass(c); VkCommandBuffer v = c->c;
    PERLU(c->nu + 256 <= 4u << 20); std::memcpy(c->u.p + c->nu, ubo, 256); const uint32_t geser = c->nu; c->nu += 256;
    VkDescriptorSet s[2]; VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, c->kd, 2, ts}; OK(vkAllocateDescriptorSets(dev, &ai, s)); const VkDescriptorBufferInfo bi{c->u.b, 0, 256}; VkDescriptorImageInfo im[2];
    for (int j = 0; j < 2; ++j) {
        const uint32_t g = c->h[j] & 0xFFFFF, q = c->h[j] >> 20; PERLU(g < c->nG && q < c->nS); auto [mg, og] = cariA(c->desG + g * 32); auto [ms, os] = cariA(c->desS + q * 32); Nyata *ny = B<DesG>(mg->b.p + og).n; VkSampler sm = B<DesS>(ms->b.p + os).s; PERLU(ny && sm);
        c->jejak.push_back([ny, j] { baca(ny, true, j ? "tekstur tujuan" : "tekstur"); }); if (ny == c->rc) lapor("tekstur = target sendiri"); im[j] = {sm, ny->v, VK_IMAGE_LAYOUT_GENERAL};
    }
    VkWriteDescriptorSet w[2]{}; w[0].sType = w[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; w[0].dstSet = s[0]; w[0].descriptorCount = 1; w[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; w[0].pBufferInfo = &bi; w[1].dstSet = s[1]; w[1].descriptorCount = 2; w[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w[1].pImageInfo = im; vkUpdateDescriptorSets(dev, 2, w, 0, nullptr);
    vkCmdBindPipeline(v, VK_PIPELINE_BIND_POINT_GRAPHICS, pipaVk(c)); vkCmdBindDescriptorSets(v, VK_PIPELINE_BIND_POINT_GRAPHICS, tp, 0, 2, s, 1, &geser);
    const VkViewport vp{c->vp.x, c->vp.y + 0.5f * c->vp.height - c->skalaY, c->vp.width, 2 * c->skalaY, c->vp.near, c->vp.far}; const VkRect2D sc{{int32_t(c->sc.x), int32_t(c->sc.y)}, {c->sc.width, c->sc.height}}; vkCmdSetViewport(v, 0, 1, &vp); vkCmdSetScissor(v, 0, 1, &sc); vkCmdSetBlendConstants(v, c->bc);
    auto [bv, ov] = cariA(c->vtx); auto [bx, ox] = cariA(c->idx); vkCmdBindVertexBuffers(v, 0, 1, &bv->b.b, &ov); vkCmdBindIndexBuffer(v, bx->b.b, ox, VK_INDEX_TYPE_UINT16); vkCmdDrawIndexed(v, n, k, a, t, i);
}
void dkCmdBufCopyBufferToImage(DkCmdBuf c, DkCopyBuf const *s, DkImageView const *d, DkImageRect const *r, uint32_t f)
{
    PERLU(!f && !s->rowLength && !s->imageHeight && !(s->addr & 3)); akhirPass(c); const Gbr &g = G(d); batas(r, g); c->jejak.push_back([n = g.n] { tulis(n, true, "unggahan ke hasil gambar"); }); auto [b, o] = cariA(s->addr);
    VkBufferImageCopy k{}; k.bufferOffset = o; k.imageSubresource = lw; k.imageOffset = {int32_t(r->x), int32_t(r->y), 0}; k.imageExtent = {r->width, r->height, 1}; vkCmdCopyBufferToImage(c->c, b->b.b, g.n->i, VK_IMAGE_LAYOUT_GENERAL, 1, &k);
}
void dkCmdBufCopyImageToBuffer(DkCmdBuf c, DkImageView const *s, DkImageRect const *r, DkCopyBuf const *d, uint32_t f)
{
    PERLU(!f && !d->rowLength && !d->imageHeight); akhirPass(c); const Gbr &g = G(s); batas(r, g); c->jejak.push_back([n = g.n] { baca(n, false, "baca balik"); }); auto [b, o] = cariA(d->addr);
    VkBufferImageCopy k{}; k.bufferOffset = o; k.imageSubresource = lw; k.imageOffset = {int32_t(r->x), int32_t(r->y), 0}; k.imageExtent = {r->width, r->height, 1}; vkCmdCopyImageToBuffer(c->c, g.n->i, VK_IMAGE_LAYOUT_GENERAL, b->b.b, 1, &k);
}
void dkCmdBufCopyImage(DkCmdBuf c, DkImageView const *a, DkImageRect const *ra, DkImageView const *b, DkImageRect const *rb, uint32_t f)
{
    PERLU(!f && ra->width == rb->width && ra->height == rb->height); akhirPass(c); const Gbr &x = G(a), &y = G(b); batas(ra, x); batas(rb, y); PERLU(x.n->z == y.n->z); c->jejak.push_back([n = x.n] { baca(n, false, "sumber salinan"); }); c->jejak.push_back([n = y.n] { tulis(n, true, "tujuan salinan"); });
    VkImageCopy k{}; k.srcSubresource = k.dstSubresource = lw; if (x.n->z) k.srcSubresource.aspectMask = k.dstSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT; k.srcOffset = {int32_t(ra->x), int32_t(ra->y), 0}; k.dstOffset = {int32_t(rb->x), int32_t(rb->y), 0}; k.extent = {ra->width, ra->height, 1}; vkCmdCopyImage(c->c, x.n->i, VK_IMAGE_LAYOUT_GENERAL, y.n->i, VK_IMAGE_LAYOUT_GENERAL, 1, &k);
}
void dkCmdBufBlitImage(DkCmdBuf c, DkImageView const *a, DkImageRect const *ra, DkImageView const *b, DkImageRect const *rb, uint32_t f, uint32_t)
{
    PERLU(!(f & ~DkBlitFlag_FilterLinear)); akhirPass(c); const Gbr &x = G(a), &y = G(b); batas(ra, x); batas(rb, y); PERLU(x.t.tanda & y.t.tanda & DkImageFlags_Usage2DEngine); c->jejak.push_back([n = x.n] { baca(n, true, "sumber blit"); }); c->jejak.push_back([n = y.n] { tulis(n, true, "tujuan blit"); });
    VkImageBlit k{}; k.srcSubresource = k.dstSubresource = lw; k.srcOffsets[0] = {int32_t(ra->x), int32_t(ra->y), 0}; k.srcOffsets[1] = {int32_t(ra->x + ra->width), int32_t(ra->y + ra->height), 1}; k.dstOffsets[0] = {int32_t(rb->x), int32_t(rb->y), 0}; k.dstOffsets[1] = {int32_t(rb->x + rb->width), int32_t(rb->y + rb->height), 1};
    vkCmdBlitImage(c->c, x.n->i, VK_IMAGE_LAYOUT_GENERAL, y.n->i, VK_IMAGE_LAYOUT_GENERAL, 1, &k, f ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
}

DkQueue dkQueueCreate(DkQueueMaker const *m) { PERLU(m->commandMemorySize >= DK_QUEUE_MIN_CMDMEM_SIZE && m->flushThreshold >= DK_MEMBLOCK_ALIGNMENT && m->flushThreshold <= m->commandMemorySize && !(m->perWarpScratchMemorySize & 511)); return new Queue; }
bool dkQueueIsInErrorState(DkQueue) { return false; }
void dkQueueSubmitCommands(DkQueue, DkCmdList l)
{
    if (!baru.empty()) {
        OK(vkQueueWaitIdle(an)); static VkCommandBuffer c = cmdBaru(); mulaiVk(c); std::vector<VkImageMemoryBarrier> b;
        for (Nyata *n : baru) { VkImageMemoryBarrier x{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER}; x.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT; x.newLayout = VK_IMAGE_LAYOUT_GENERAL; x.srcQueueFamilyIndex = x.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; x.image = n->i; x.subresourceRange = {VkImageAspectFlags(n->z ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1}; b.push_back(x); }
        baru.clear(); vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, uint32_t(b.size()), b.data()); OK(vkEndCommandBuffer(c)); kirimVk(c); OK(vkQueueWaitIdle(an));
    }
    for (auto &f : reinterpret_cast<DkCmdBuf>(l)->jejak) f();
    kirimVk(reinterpret_cast<DkCmdBuf>(l)->c);
}
void dkQueueSignalFence(DkQueue, DkFence *f, bool) { f->_storage[0] = 1; }
void dkQueueFlush(DkQueue) {}
void dkQueueWaitIdle(DkQueue) { OK(vkQueueWaitIdle(an)); }
DkResult dkFenceWait(DkFence *f, int64_t) { if (f->_storage[0]) OK(vkQueueWaitIdle(an)); f->_storage[0] = 0; return DkResult_Success; }

void dkShaderInitialize(DkShader *o, DkShaderMaker const *m)
{
    PERLU(!(m->codeOffset & 255) && m->codeMem->tanda & DkMemBlockFlags_Code); const uint8_t *p = m->codeMem->b.p + m->codeOffset; uint32_t h[3]; std::memcpy(h, p, 12); PERLU(!std::memcmp(p, "SPVK", 4) && m->codeOffset + h[2] + DK_SHADER_CODE_UNUSABLE_SIZE <= m->codeMem->n); std::vector<uint32_t> w(h[2] / 4); std::memcpy(w.data(), p + 12, h[2]);
    VkShaderModuleCreateInfo i{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO}; i.codeSize = h[2]; i.pCode = w.data(); Shd s{}; s.fs = h[1]; OK(vkCreateShaderModule(dev, &i, nullptr, &s.m)); B<Shd>(o) = s;
}
bool dkShaderIsValid(DkShader const *s) { return B<Shd>(s).m; }

void dkImageLayoutInitialize(DkImageLayout *o, DkImageLayoutMaker const *m) { PERLU(m->type == DkImageType_2D && m->mipLevels == 1 && m->dimensions[0] && m->dimensions[1] && (m->format == DkImageFormat_RGBA8_Unorm || m->format == DkImageFormat_ZF32)); B<Tata>(o) = {m->dimensions[0], m->dimensions[1], m->flags, m->format == DkImageFormat_ZF32}; }
uint32_t dkImageLayoutGetAlignment(DkImageLayout const *l) { const Tata &t = B<Tata>(l); return t.z || t.tanda & DkImageFlags_HwCompression ? 0x10000 : 512; }
uint64_t dkImageLayoutGetSize(DkImageLayout const *l) { const Tata &t = B<Tata>(l); const uint64_t r = dkImageLayoutGetAlignment(l); return ((uint64_t(t.w + 15) & ~15u) * ((t.h + 7) & ~7u) * 4 + r - 1) / r * r; }
void dkImageInitialize(DkImage *o, DkImageLayout const *l, DkMemBlock m, uint32_t a)
{
    const Tata &t = B<Tata>(l); const uint32_t n = uint32_t(dkImageLayoutGetSize(l)); PERLU(m->tanda & DkMemBlockFlags_Image && !(a & (dkImageLayoutGetAlignment(l) - 1)) && a + n <= m->n);
    for (auto i = m->isi.begin(); i != m->isi.end();) if (i->first < a + n && a < i->first + i->second.first) { buangNyata(i->second.second); i = m->isi.erase(i); } else ++i;     // memori dipakai ulang
    auto *g = new Nyata{}; g->w = t.w; g->h = t.h; g->z = t.z; VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO}; ci.imageType = VK_IMAGE_TYPE_2D; ci.format = t.z ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM; ci.extent = {t.w, t.h, 1}; ci.mipLevels = ci.arrayLayers = 1; ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | (t.z ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT); OK(vkCreateImage(dev, &ci, nullptr, &g->i));
    VkMemoryRequirements r; vkGetImageMemoryRequirements(dev, g->i, &r); VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, tJenis(r.memoryTypeBits, 0)}; OK(vkAllocateMemory(dev, &ai, nullptr, &g->m)); OK(vkBindImageMemory(dev, g->i, g->m, 0));
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO}; vi.image = g->i; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = ci.format; vi.subresourceRange = {VkImageAspectFlags(t.z ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1}; OK(vkCreateImageView(dev, &vi, nullptr, &g->v));
    m->isi[a] = {n, g}; baru.push_back(g); B<Gbr>(o) = {t, g};
}
void dkImageDescriptorInitialize(DkImageDescriptor *o, DkImageView const *v, bool, bool) { std::memset(o, 0, sizeof *o); const DesG d{G(v).n}; std::memcpy(o, &d, sizeof d); }
void dkSamplerDescriptorInitialize(DkSamplerDescriptor *o, DkSampler const *s)
{
    VkSamplerCreateInfo i{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO}; i.minFilter = s->minFilter == DkFilter_Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST; i.magFilter = s->magFilter == DkFilter_Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST; auto w = [](DkWrapMode m) { PERLU(m == DkWrapMode_Repeat || m == DkWrapMode_ClampToEdge); return m == DkWrapMode_Repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; };
    i.addressModeU = w(s->wrapMode[0]); i.addressModeV = w(s->wrapMode[1]); i.addressModeW = w(s->wrapMode[2]); DesS d; OK(vkCreateSampler(dev, &i, nullptr, &d.s)); std::memset(o, 0, sizeof *o); std::memcpy(o, &d, sizeof d);
}

DkSwapchain dkSwapchainCreate(DkSwapchainMaker const *m) { auto *s = new Swapchain; for (uint32_t i = 0; i < m->numImages; ++i) { PERLU(B<Gbr>(m->pImages[i]).t.tanda & DkImageFlags_UsagePresent); s->g.push_back(m->pImages[i]); } const Tata &t = B<Gbr>(s->g[0]).t; s->b = bufBaru(VkDeviceSize(t.w) * t.h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT); s->c = cmdBaru(); return s; }
void dkSwapchainDestroy(DkSwapchain s) { delete s; }
void dkSwapchainSetSwapInterval(DkSwapchain, uint32_t) {}
int dkQueueAcquireImage(DkQueue, DkSwapchain s) { return int(s->ke++ % s->g.size()); }
void dkQueuePresentImage(DkQueue, DkSwapchain s, int i)
{
    if (!g_dkTampil) return;
    const Gbr &g = B<Gbr>(s->g[size_t(i)]); OK(vkQueueWaitIdle(an)); mulaiVk(s->c); sepagar(s->c); VkBufferImageCopy k{}; k.imageSubresource = lw; k.imageExtent = {g.t.w, g.t.h, 1}; vkCmdCopyImageToBuffer(s->c, g.n->i, VK_IMAGE_LAYOUT_GENERAL, s->b.b, 1, &k); OK(vkEndCommandBuffer(s->c)); kirimVk(s->c); OK(vkQueueWaitIdle(an));
    g_dkTampil(s->b.p, g.t.w, g.t.h);
}
}
