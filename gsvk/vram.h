// Memori lokal GS di sisi CPU: alamat piksel lewat tabel per format, pembacaan tekstur, dan CLUT.
#pragma once
#include "runtime/gs/gs_types.h"
#include <cstdint>
namespace gsvk {
constexpr uint32_t VRAM_BYTE = 4u << 20, HALAMAN = 512, BYTE_HALAMAN = 8192;
struct Format { uint8_t lebar, tinggi, bit; };          // log2 ukuran halaman dan bit per texel di memori
Format format(uint32_t psm);
inline bool terindeks4(uint32_t p) { return p == GS_PSM_T4 || p == GS_PSM_T4HL || p == GS_PSM_T4HH; }
inline bool terindeks8(uint32_t p) { return p == GS_PSM_T8 || p == GS_PSM_T8H; }
inline bool terindeks(uint32_t p) { return terindeks4(p) || terindeks8(p); }
inline bool enambelas(uint32_t p) { return p == GS_PSM_CT16 || p == GS_PSM_CT16S || p == GS_PSM_Z16 || p == GS_PSM_Z16S; }
void tabelSiap();
struct UkuranBlok { uint8_t lebar, tinggi; };            // log2 ukuran blok 256 byte
UkuranBlok ukuranBlok(uint32_t psm);
// Tulis satu blok: `asal` = piksel kiri atas blok di gambar lurus selebar `lebar` piksel (format sama dengan psm).
void tulisBlok(uint8_t *vram, uint32_t psm, uint32_t blok, const uint8_t *data, uint32_t lebar, uint32_t bx, uint32_t by);
uint32_t alamat(uint32_t psm, uint32_t blok, uint32_t bw, uint32_t x, uint32_t y);   // byte (T4: nibble)
uint32_t blokUjung(uint32_t psm, int x, int y);        // nomor blok terbesar dalam halaman untuk persegi (0,0)-(x,y)
// Panggil f(halaman) untuk tiap halaman yang disentuh persegi [x0,x1]x[y0,y1].
template <class F> void tiapHalaman(uint32_t psm, uint32_t blok, uint32_t bw, int x0, int y0, int x1, int y1, F &&f)
{
    const Format k = format(psm); const uint32_t langkah = bw * 64u >> k.lebar ? bw * 64u >> k.lebar : 1u;
    // Alas yang tidak pas halaman hanya menyentuh halaman berikutnya bila blok terjauhnya melewati batas.
    const bool satu = x0 >> k.lebar == x1 >> k.lebar && y0 >> k.tinggi == y1 >> k.tinggi;
    const uint32_t lebih = blok % 32u + (satu ? blokUjung(psm, x1, y1) : 31u) > 31u ? 1u : 0u;
    for (int py = y0 >> k.tinggi; py <= y1 >> k.tinggi; ++py)
        for (int px = x0 >> k.lebar; px <= x1 >> k.lebar; ++px)
            for (uint32_t e = 0; e <= lebih; ++e) f((blok / 32u + uint32_t(py) * langkah + uint32_t(px) + e) % HALAMAN);
}
uint32_t warna16(uint32_t c);                           // 5551 -> 8888 tanpa TEXA
// Isi `keluar` (RGBA8) dari VRAM. `clut` untuk format terindeks. amin/amax: rentang alfa hasil.
void bacaTekstur(const uint8_t *vram, uint32_t psm, uint32_t blok, uint32_t bw, int x0, int y0, int w, int h,
                 const uint32_t *clut, const GSTexaReg &texa, uint32_t *keluar, uint8_t &amin, uint8_t &amax);
struct Clut {
    uint16_t isi[512]{}; uint32_t cbp[2]{}; uint64_t versi = 1;
    bool muat(const uint8_t *vram, const GSTex0Reg &, const GSTexClutReg &);
    void bentang(const GSTex0Reg &, const GSTexaReg &, uint32_t *rgba, unsigned n) const;
};
uint64_t sidikCepat(const void *p, size_t n);            // CRC32C dua jalur, untuk data besar
uint64_t sidik(const void *p, size_t n, uint64_t awal);
}
