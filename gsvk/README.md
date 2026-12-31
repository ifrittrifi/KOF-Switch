# gsvk — perender GS (PS2) ke Vulkan

Menggantikan perender GS perangkat lunak di game PS2 hasil PS2Recomp. Tidak tahu apa pun soal game tertentu, jadi folder ini
bisa disalin utuh ke port lain. Dipakai di Switch lewat MesaBO2-Switch (NVK) dan di PC lewat driver Vulkan 1.1 apa pun.

## Memakainya di game lain
1. Terapkan `patches/ps2recomp.patch` (menambah `Hemat/Keadaan/Prim/Tampil` di `GSRasterBackend`, thread grafis, dan pengait
   `g_buatPerender`).
2. Tautkan `gsvk.cpp`, `alat.cpp`, `vram.cpp` (`-O2`; x86 perlu `-msse4.2`, ARM perlu `+crc`).
3. Isi pengaitnya:

```cpp
struct Layar : GsvkLayar {                       // tujuan gambar akhir: swapchain, gambar lepas, dsb.
    bool mulai(VkCommandBuffer &c, VkImage &g, VkExtent2D &l, uint64_t vsync) override;   // c sedang merekam,
    void selesai() override;                                                              // g = TRANSFER_DST_OPTIMAL
};
std::unique_ptr<GSRasterBackend> buat() {
    GsvkAlat a{instance, fisik, alat, antrean, keluarga, gipa, gdpa};
    GsvkAturan r; r.layar = &layar; r.skala = 2; r.folder = "tempat cache pipeline";
    return gsvk_buat(a, r);
}
g_buatPerender = buat;                            // sebelum PS2Runtime::run()
```
Contoh lengkap: `host/host_switch.cpp` (Switch) dan `host/layar_sim.cpp` (tanpa jendela).

## Jalan pintas per game
Buat turunan `GsvkProfil` di folder game (lihat `profil/`), jangan mengubah inti. `keadaan()` boleh mengubah atau membuang
gambar sebelum dipakai. Tanpa profil, game harus tetap tampil benar.

## Bagian
- `alat.*`   lapisan Vulkan: memori, gambar, slot frame. Semua panggilan GPU lewat sini; backend lain diganti di sini.
- `vram.*`   susunan memori GS, CLUT, pembacaan tekstur, sidik isi blok.
- `gsvk.cpp` target gambar, tekstur, kepemilikan halaman (CPU atau GPU), pencampuran, penyajian.
- `shader/`  GLSL; `tools/buat_shader.sh <glslang>` menghasilkan `shader_spv.h`.

## Yang perlu diketahui
- Alpha target disimpan sebagai min(As/128, 1), jadi pencampuran tidak butuh dual-source.
- Tekstur dikenali dari sidik isi blok 256 bait: unggahan ulang yang isinya sama tidak memakan GPU.
- Isi VRAM hanya dibaca balik dari GPU bila CPU benar-benar membutuhkannya.
- Hal yang belum ditangani dicatat sekali di log dengan awalan `[gsvk]` (mis. PABE, COLCLAMP, FBMSK sebagian, DATE). Bila muncul di game
  lain, itulah yang harus ditambah lebih dulu.
- Alat uji: `GSVK_UJI=folder:vsync,...` menyimpan gambar pembanding dari perender acuan, `GSVK_RINCI=frame` merinci isi satu frame.
