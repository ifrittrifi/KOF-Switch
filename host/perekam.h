// Alat ukur otomatis: data tiap frame, perekam layar, potret, cuplikan profil dan log dalam satu zip.
// Dipakai di Switch dan di simulasi. Semua kerja berat (baca gambar, JPEG, zip, tulis SD) ada di thread "perekam"
// yang prioritasnya paling rendah; thread game hanya menitipkan data. Cara membaca: docs/alat-ukur.md.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace perekam {
struct Atur {
    std::string awalan;                     // "/switch/KOF-Switch/KOF-Switch-laporan" -> awalan-1.zip, -2.zip, ...
    std::string log;                        // berkas log yang ikut disalin ke zip; boleh kosong
    std::string versi;
    bool layar = true;                      // rekam video dan potret
    void (*utas)(const char *) = nullptr;   // dipanggil di awal thread perekam (prioritas, inti)
    std::vector<uint8_t> (*peta)() = nullptr;   // peta kode (map.gz) dari dalam NRO
};
// Satu baris perf. utas[] menurut namaUtas(); semua waktu dalam milidetik.
struct Frame {
    uint64_t vsync; float selang, utas[8], gpu, tungguGpu, tungguLayar;
    uint32_t prim, gambar, pass, tekstur, balik, pipa, suaraPutus, tombol; bool tiga;    // tiga = adegan 3D (bertarung)
};
void mulai(const Atur &);
bool jalan();
bool lambat();                              // rata 20 frame terakhir di bawah 56 fps
void namaUtas(int ke, const char *nama);
void frame(const Frame &);
enum Minta { Tidak, Video, Potret };
Minta minta(uint64_t vsync, bool tiga);     // gambar apa yang diperlukan dari frame ini
// piksel RGBA milik pemanggil; *pakai ditulis 0 setelah selesai dibaca.
void gambar(Minta jenis, uint64_t vsync, const uint8_t *piksel, int w, int h, std::atomic<int> *pakai);
void serah(const std::string &nama, std::vector<uint8_t> &&isi);      // berkas apa saja
void dilewati();                            // gambar dilewati karena perekam belum selesai dengan yang lama
void selesai();                             // tulis semua yang tersisa
}
