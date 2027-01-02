// gsdk: jalur GPU deko3d untuk gsvk. Lihat gsdk/README.md.
// gsvk memanggil GPU hanya lewat tabel fungsi (GsvkAlat::gdpa/gipa). Folder ini mengisi tabel itu langsung dengan perintah
// deko3d, jadi perender, profil game dan jalur Vulkan (MesaBO2) tidak berubah sama sekali.
#pragma once
#include "gsvk.h"

struct GsdkAtur {
    void *jendela = nullptr;                                    // NWindow *
    void (*ukuran)(uint32_t &lebar, uint32_t &tinggi) = nullptr; // ukuran gambar layar; boleh berubah (dok <-> genggam)
    bool fps = false;                                           // tampilkan angka FPS di sudut kiri atas
    void (*log)(const char *) = nullptr;
};
bool gsdk_mulai(const GsdkAtur &, GsvkAlat &alat, GsvkLayar *&layar);
uint32_t gsdk_fps();
double gsdk_detikGpu();                                          // jumlah waktu GPU bekerja sejak awal (terlambat beberapa frame)
