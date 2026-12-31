// gsvk: perender GS (PS2) -> Vulkan, umum untuk game PS2 hasil PS2Recomp. Lihat gsvk/README.md.
// Tidak ada pengetahuan tentang game tertentu di folder ini; jalan pintas per game masuk lewat GsvkProfil.
#pragma once
#include <utility>
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>
#include "runtime/gs/gs_backend.h"
#include <memory>

// Alat Vulkan diberikan dari luar (MesaBO2 di Switch, SwiftShader di simulasi). Antreannya hanya dipakai thread GS.
struct GsvkAlat {
    VkInstance instance; VkPhysicalDevice fisik; VkDevice alat; VkQueue antre; uint32_t keluarga;
    PFN_vkGetInstanceProcAddr gipa; PFN_vkGetDeviceProcAddr gdpa;
};
// Layar tujuan. mulai() memberi command buffer yang sedang merekam dan gambar bertata letak TRANSFER_DST_OPTIMAL.
struct GsvkLayar {
    virtual ~GsvkLayar() = default;
    virtual bool mulai(VkCommandBuffer &cmd, VkImage &gambar, VkExtent2D &luas, uint64_t vsync) = 0;
    virtual void selesai() = 0;
};
// Jalan pintas khusus game; semua boleh dibiarkan kosong. Dipanggil di thread GS.
struct GsvkProfil {
    virtual ~GsvkProfil() = default;
    virtual const char *nama() const { return "umum"; }
    // Ubah keadaan gambar sebelum dipakai; false = lewati primitif dengan keadaan ini.
    virtual bool keadaan(GSDrawState &) { return true; }
    // Widescreen: true = gambar vsync ini mengisi layar 16:9 (game sudah melebarkan sudut pandang 3D-nya sendiri).
    virtual bool lebar(uint64_t) { return false; }
    // Selama lebar: gambar 2D bertekstur di bidang terdepan (HUD) dirapatkan ke tengah supaya tidak ikut melebar.
    virtual bool rapatkan2d() { return true; }
    // Letak satu primitif 2D pada layar 16:9 (kotak dalam koordinat 640 x 448). Skala mendatar selalu 1:1 terhadap tegak;
    // hanya Regang yang memanjangkan bagian polos di antara sabuk().first dan sabuk().second (dicerminkan di sisi kanan).
    enum class Letak { Tengah, Kiri, Kanan, Regang, Utuh };
    virtual Letak letak2d(float x0, float, float x1, float) { return x1 - x0 < 636 ? Letak::Tengah : Letak::Utuh; }
    virtual std::pair<float, float> sabuk() { return {0.f, 320.f}; }
};
struct GsvkAturan {
    int skala = 2;                         // kelipatan resolusi; tidak pernah diturunkan sendiri
    const char *folder = nullptr;          // tempat cache pipeline; null = tidak disimpan
    GsvkLayar *layar = nullptr;
    GsvkProfil *profil = nullptr;
    void (*log)(const char *) = nullptr;
    void (*utas)(const char *nama) = nullptr;            // dipanggil di awal thread GS (atur inti prosesor, dsb.)
    bool (*lewati)(uint64_t vsync) = nullptr;            // simulasi: true = jangan menggambar (mempercepat menuju adegan tertentu)
};
struct GsvkHitung { uint64_t frame, prim, gambar, pass, unggahTekstur, bacaBalik, pipa; double detikGs, detikTunggu; };

std::unique_ptr<GSRasterBackend> gsvk_buat(const GsvkAlat &, const GsvkAturan &);
GsvkHitung gsvk_hitung();
