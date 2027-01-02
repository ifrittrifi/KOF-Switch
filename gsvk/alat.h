// Lapisan tipis di atas Vulkan 1.0: tabel fungsi, memori, gambar, buffer per slot. Tidak tahu apa-apa soal PS2.
#pragma once
#include "gsvk.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <unordered_map>
#include <vector>

#define GSVK_FUNGSI(X) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkAllocateMemory) X(vkFreeMemory) X(vkBindImageMemory) \
    X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) \
    X(vkBindBufferMemory) X(vkMapMemory) X(vkCreateRenderPass) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) X(vkCreateShaderModule) \
    X(vkCreateDescriptorSetLayout) X(vkCreatePipelineLayout) X(vkCreateGraphicsPipelines) X(vkCreateDescriptorPool) \
    X(vkResetDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreateSampler) X(vkCmdPipelineBarrier) \
    X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdCopyImage) X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) X(vkCmdBindPipeline) \
    X(vkCmdBindDescriptorSets) X(vkCmdBindVertexBuffers) X(vkCmdBindIndexBuffer) X(vkCmdSetViewport) X(vkCmdSetScissor) \
    X(vkCmdSetBlendConstants) X(vkCmdDrawIndexed) X(vkCmdBlitImage) X(vkCmdClearColorImage) X(vkCmdClearDepthStencilImage) \
    X(vkCmdPushConstants) X(vkCreatePipelineCache) X(vkGetPipelineCacheData) X(vkCreateCommandPool) X(vkAllocateCommandBuffers) \
    X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkResetCommandPool) X(vkQueueSubmit) X(vkCreateFence) X(vkWaitForFences) \
    X(vkResetFences) X(vkDeviceWaitIdle)

namespace gsvk {
#define X(n) extern PFN_##n n##_;
GSVK_FUNGSI(X)
#undef X
extern GsvkAlat A;
extern GsvkHitung H;
void catat(const char *f, ...) __attribute__((format(printf, 1, 2)));
bool sekali(const char *kunci);            // true hanya pertama kali; untuk mencatat hal yang belum ditangani
#define VK_OK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) gsvk::catat("[gsvk] gagal %d: %s", int(r_), #x); } while (0)

constexpr unsigned SLOT = 3;               // frame yang boleh masih dikerjakan GPU
extern uint64_t detak;                     // nomor kiriman sekarang

struct Potong { VkDeviceMemory mem; VkDeviceSize awal, besar; uint32_t blok; };
struct Gambar {
    VkImage img = VK_NULL_HANDLE; VkImageView view = VK_NULL_HANDLE; Potong p{};
    int w = 0, h = 0; VkFormat fmt{}; uint64_t nomor = 0;      // nomor tidak pernah dipakai ulang
    explicit operator bool() const { return img != VK_NULL_HANDLE; }
};
Gambar gambarBaru(int w, int h, VkFormat, VkImageUsageFlags, VkImageAspectFlags = VK_IMAGE_ASPECT_COLOR_BIT);
void gambarBuang(Gambar &, VkFramebuffer = VK_NULL_HANDLE);     // dibebaskan setelah GPU pasti selesai
void tataLetak(VkCommandBuffer, const Gambar &, VkImageLayout dari, VkImageLayout ke, VkImageAspectFlags = VK_IMAGE_ASPECT_COLOR_BIT);

// Memori yang terlihat CPU, dibagi per slot; potongan besar bertambah bila perlu dan dipakai ulang tiap putaran.
struct Kepingan { VkBuffer buf; uint8_t *p; VkDeviceSize awal; };
Kepingan ambil(VkDeviceSize n, VkDeviceSize rata = 16);
Kepingan bufferTetap(VkDeviceSize n);      // milik pemanggil selamanya, tidak ikut putaran slot

bool alatSiap(const GsvkAlat &, void (*log)(const char *));
VkCommandBuffer cmdUtama();                // gambar
VkCommandBuffer cmdMuat();                 // unggah tekstur; selalu dijalankan sebelum cmdUtama
void kirim(bool tunggu);                   // kirim keduanya, pindah slot
}
