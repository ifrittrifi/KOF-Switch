#pragma once
#include <atomic>
#include <cstdint>
// Kumpulan titik berkoordinat klip, diselipkan di antara paket GIF biasa supaya urutannya tetap:
//   qword 0: {EOP, PRIM seperti GIFTAG asli, KOF_ASLI_TANDA, jumlah titik | jumlah indeks << 16}; qword 1: kotak layar {x0, y0, x1, y1}
//   lalu titik 32 byte {x, y, z, w, s, t, RGBA, kabut} dan indeks 16 bit. x, y, z sudah termasuk geser layar * w.
constexpr uint32_t KOF_ASLI_TANDA = 0x464F4B21u;
struct KofAsliHitung { uint64_t kumpulan = 0, titik = 0, luar = 0, tolak[16]{}; };
extern KofAsliHitung g_asli;                 // hanya ditulis thread grafis
extern std::atomic<bool> g_asliBoleh;        // ditulis backend: adegan ini boleh memakai jalur langsung
void laporAsli();                            // satu baris ke log
