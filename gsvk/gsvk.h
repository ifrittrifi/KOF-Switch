// gsvk: perender GS (PS2) -> Vulkan, umum untuk game PS2 hasil PS2Recomp. Lihat gsvk/README.md.
// Tidak ada pengetahuan tentang game tertentu di folder ini; jalan pintas per game masuk lewat GsvkProfil.
#pragma once
#include <atomic>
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
    // Widescreen: true = gambar frame berikutnya mengisi layar 16:9, bukan 4:3.
    virtual bool lebar(uint64_t) { return false; }
    // Tata letak satu primitif pada layar 16:9. Bidang gambar tetap 640 satuan, tetapi tampil 4/3 kali lebih lebar, jadi bentuk
    // hanya tetap benar bila skala mendatarnya 0,75. Hasilnya daftar potongan: bagian a..b dari primitif dipindah ke A..B
    // (A > B = dicerminkan); primitif dipotong pada batasnya, dan satu bagian boleh dipakai beberapa kali untuk menyambung latar.
    // n = 0: gambar apa adanya (adegan 3D yang sudut pandangnya sudah dilebarkan game, efek layar penuh).
    struct Potong { float a, b, A, B; };
    // true = selama frame ini primitif di belakang bidang Z terdepan tidak pernah diubah susun(), jadi tidak perlu ditanyakan satu per satu.
    virtual bool tigaDimensiUtuh() const { return false; }
    struct Bidang { float x0, y0, x1, y1, z; bool depan, tekstur, dariLayar, sprite; };    // z mentah GS; depan: di bidang Z terdepan (2D)
    virtual const Potong *susun(const Bidang &, int &n) { n = 0; return nullptr; }
};
struct GsvkHitung { uint64_t frame, prim, gambar, pass, unggahTekstur, bacaBalik, pipa; double detikGs, detikTunggu, detikLayar; };
// Alat ukur dari luar; semua dipanggil di thread GS dan tidak boleh lama. Gambarnya diambil lewat GPU dan baru diserahkan
// beberapa frame kemudian, jadi perender tidak pernah menunggu.
struct GsvkUkur {
    virtual ~GsvkUkur() = default;
    virtual void frame(uint64_t vsync, const GsvkHitung &) = 0;            // tiap frame; hitungan sejak awal
    virtual int minta(uint64_t vsync, int &w, int &h) = 0;                 // jenis gambar yang diperlukan (0 = tidak ada) dan ukurannya
    // Piksel RGBA tetap sah sampai *pakai ditulis 0 (boleh dari thread lain).
    virtual void gambar(int jenis, uint64_t vsync, const uint8_t *piksel, int w, int h, std::atomic<int> *pakai) = 0;
    virtual void dilewati() {}                                             // semua penampung masih dipakai
};
struct GsvkAturan {
    int skala = 2;                         // kelipatan resolusi; tidak pernah diturunkan sendiri
    const char *folder = nullptr;          // tempat cache pipeline; null = tidak disimpan
    GsvkLayar *layar = nullptr;
    GsvkProfil *profil = nullptr;
    GsvkUkur *ukur = nullptr;
    void (*log)(const char *) = nullptr;
    void (*utas)(const char *nama) = nullptr;            // dipanggil di awal thread GS (atur inti prosesor, dsb.)
    void (*jalurKlip)(bool boleh) = nullptr;             // tiap frame: boleh tidaknya segitiga dikirim lewat SegitigaKlip
    bool (*lewati)(uint64_t vsync) = nullptr;            // simulasi: true = jangan menggambar (mempercepat menuju adegan tertentu)
};

std::unique_ptr<GSRasterBackend> gsvk_buat(const GsvkAlat &, const GsvkAturan &);
GsvkHitung gsvk_hitung();
