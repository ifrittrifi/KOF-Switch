#include "vram.h"
#include "runtime/gs/ps2_gs_common.h"
#include "runtime/gs/ps2_gs_psmct16.h"
#include "runtime/gs/ps2_gs_psmct32.h"
#include "runtime/gs/ps2_gs_psmt4.h"
#include "runtime/gs/ps2_gs_psmt8.h"
#include "runtime/gs/ps2_gs_memory.h"
#include <algorithm>
#include <cstring>
namespace gsvk {
// Isi satu halaman selalu sama susunannya, jadi alamat = blok awal + nomor halaman + tabel[y][x].
static uint16_t t32[32][64], tz32[32][64], t16[64][64], t16s[64][64], tz16[64][64], tz16s[64][64], t8[64][128], t4[128][128];
Format format(uint32_t p)
{
    if (enambelas(p)) return {6, 6, 16};
    if (p == GS_PSM_T8) return {7, 6, 8};
    if (p == GS_PSM_T4) return {7, 7, 4};
    return {6, 5, 32};
}
static const uint16_t *baris(uint32_t p, uint32_t y)
{
    switch (p) {
    case GS_PSM_CT16: return t16[y & 63]; case GS_PSM_CT16S: return t16s[y & 63];
    case GS_PSM_Z16: return tz16[y & 63]; case GS_PSM_Z16S: return tz16s[y & 63];
    case GS_PSM_T8: return t8[y & 63]; case GS_PSM_T4: return t4[y & 127];
    case GS_PSM_Z32: case GS_PSM_Z24: return tz32[y & 31];
    default: return t32[y & 31];
    }
}
void tabelSiap()
{
    const auto fz32 = GSMem::TargetPixelOffset(GS_PSM_Z32), f32 = GSMem::TargetPixelOffset(GS_PSM_CT32), f16 = GSMem::TargetPixelOffset(GS_PSM_CT16),
               f16s = GSMem::TargetPixelOffset(GS_PSM_CT16S), fz16 = GSMem::TargetPixelOffset(GS_PSM_Z16), fz16s = GSMem::TargetPixelOffset(GS_PSM_Z16S);
    for (uint32_t y = 0; y < 128; ++y) for (uint32_t x = 0; x < 128; ++x) {
        if (y < 32 && x < 64) { t32[y][x] = f32(0, 1, x, y); tz32[y][x] = fz32(0, 1, x, y); }
        if (y < 64 && x < 64) { t16[y][x] = f16(0, 1, x, y); t16s[y][x] = f16s(0, 1, x, y); tz16[y][x] = fz16(0, 1, x, y); tz16s[y][x] = fz16s(0, 1, x, y); }
        if (y < 64) t8[y][x] = GSPSMT8::addrPSMT8(0, 2, x, y);
        t4[y][x] = GSPSMT4::addrPSMT4(0, 2, x, y);
    }
}
uint32_t alamat(uint32_t p, uint32_t blok, uint32_t bw, uint32_t x, uint32_t y)
{
    const Format f = format(p); const uint32_t l = std::max(bw * 64u >> f.lebar, 1u);
    const uint32_t hal = (y >> f.tinggi) * l + (x >> f.lebar), o = baris(p, y)[x & ((1u << f.lebar) - 1)];
    if (p == GS_PSM_T4) return (blok * 512u + hal * 16384u + o) & (VRAM_BYTE * 2 - 1);
    return (blok * 256u + hal * BYTE_HALAMAN + o) & (VRAM_BYTE - 1);
}
uint32_t warna16(uint32_t c) { return (c & 0x1F) << 3 | (c & 0x3E0) << 6 | (c & 0x7C00) << 9 | (c & 0x8000) << 16; }
static inline uint32_t pakaiTexa(uint32_t w, bool enam, const GSTexaReg &t)
{
    if (enam && w >> 31) return (w & 0xFFFFFF) | uint32_t(t.ta1) << 24;
    return (w & 0xFFFFFF) | (t.aem && !(w & 0xFFFFFF) ? 0u : uint32_t(t.ta0) << 24);
}
template <class F> static void isiTekstur(uint32_t psm, uint32_t blok, uint32_t bw, int x0, int y0, int w, int h, uint32_t *k, F &&ambil)
{
    const Format f = format(psm); const uint32_t l = std::max(bw * 64u >> f.lebar, 1u), pw = 1u << f.lebar;
    const bool t4_ = psm == GS_PSM_T4; const uint32_t dasar = blok * (t4_ ? 512u : 256u), satu = t4_ ? 16384u : BYTE_HALAMAN;
    for (int y = y0; y < y0 + h; ++y) {
        const uint16_t *b = baris(psm, y); const uint32_t p0 = dasar + (uint32_t(y) >> f.tinggi) * l * satu;
        for (uint32_t x = x0; x < uint32_t(x0 + w);) {
            const uint32_t a = p0 + (x >> f.lebar) * satu, i0 = x & (pw - 1), n = std::min(pw - i0, uint32_t(x0 + w) - x);
            for (uint32_t i = 0; i < n; ++i) k[i] = ambil(a + b[i0 + i]);
            k += n; x += n;
        }
    }
}
void bacaTekstur(const uint8_t *v, uint32_t psm, uint32_t blok, uint32_t bw, int x0, int y0, int w, int h, const uint32_t *clut,
                 const GSTexaReg &texa, uint32_t *k, uint8_t &amin, uint8_t &amax)
{
    constexpr uint32_t M = VRAM_BYTE - 1;
    auto dw = [v](uint32_t a) { uint32_t x; std::memcpy(&x, v + (a & M), 4); return x; };
    auto hw = [v](uint32_t a) { uint16_t x; std::memcpy(&x, v + (a & M), 2); return uint32_t(x); };
    const size_t n = size_t(w) * h;
    amin = 0; amax = 255;
    if (terindeks(psm)) {
        if (psm == GS_PSM_T8) isiTekstur(psm, blok, bw, x0, y0, w, h, k, [&](uint32_t a) { return clut[v[a & M]]; });
        else if (psm == GS_PSM_T4) isiTekstur(psm, blok, bw, x0, y0, w, h, k, [&](uint32_t a) { return clut[v[(a >> 1) & M] >> ((a & 1) * 4) & 15]; });
        else if (psm == GS_PSM_T8H) isiTekstur(psm, blok, bw, x0, y0, w, h, k, [&](uint32_t a) { return clut[dw(a) >> 24]; });
        else if (psm == GS_PSM_T4HL) isiTekstur(psm, blok, bw, x0, y0, w, h, k, [&](uint32_t a) { return clut[dw(a) >> 24 & 15]; });
        else isiTekstur(psm, blok, bw, x0, y0, w, h, k, [&](uint32_t a) { return clut[dw(a) >> 28]; });
        // cukup lihat palet; entri yang tidak dipakai hanya membuat rentang lebih longgar
        uint32_t lo = 255, hi = 0; for (unsigned i = 0; i < (terindeks4(psm) ? 16u : 256u); ++i) { lo = std::min(lo, clut[i] >> 24); hi = std::max(hi, clut[i] >> 24); }
        amin = lo; amax = hi; return;
    }
    if (enambelas(psm)) isiTekstur(psm, blok, bw, x0, y0, w, h, k, [&](uint32_t a) { return pakaiTexa(warna16(hw(a)), true, texa); });
    else if (psm == GS_PSM_CT24 || psm == GS_PSM_Z24) isiTekstur(psm, blok, bw, x0, y0, w, h, k, [&](uint32_t a) { return pakaiTexa(dw(a), false, texa); });
    else isiTekstur(psm, blok, bw, x0, y0, w, h, k, dw);
    uint32_t lo = ~0u, hi = 0; for (size_t i = 0; i < n; ++i) { lo = std::min(lo, k[i]); hi = std::max(hi, k[i]); }
    amin = lo >> 24; amax = hi >> 24;                   // alfa ada di byte teratas
}
bool Clut::muat(const uint8_t *v, const GSTex0Reg &t, const GSTexClutReg &c)
{
    if (!terindeks(t.psm)) return false;
    switch (t.cld) {
    case 1: break;
    case 2: cbp[0] = t.cbp; break;
    case 3: cbp[1] = t.cbp; break;
    case 4: if (cbp[0] == t.cbp) return false; cbp[0] = t.cbp; break;
    case 5: if (cbp[1] == t.cbp) return false; cbp[1] = t.cbp; break;
    default: return false;
    }
    const bool e = t.cpsm == GS_PSM_CT16 || t.cpsm == GS_PSM_CT16S;
    if (!e && t.cpsm != GS_PSM_CT32 && t.cpsm != GS_PSM_CT24) return false;
    const unsigned n = terindeks4(t.psm) ? 16 : 256, dasar = (t.csa & (e ? 31u : 15u)) << 4;
    const bool ekor = t.csm == 0 && !e && n == 256;     // CSM1 32-bit: hanya entri sesudah CSA yang dimuat
    bool ubah = false;
    auto taruh = [&](unsigned i, uint16_t x) { ubah |= isi[i] != x; isi[i] = x; };
    for (unsigned i = ekor ? dasar : 0; i < n; ++i) {
        uint32_t x, y, w = 1;
        if (t.csm == 0) { const unsigned s = (i & ~0x18u) | (i & 8) << 1 | (i & 16) >> 1; x = s & 15; y = s >> 4; }
        else { w = c.cbw ? c.cbw : 1; x = (uint32_t(c.cou) << 4) + i; y = c.cov; }
        const uint32_t a = alamat(t.cpsm, t.cbp, w, x, y), d = (ekor ? i : dasar + i) & (e ? 511u : 255u);
        if (e) { uint16_t h; std::memcpy(&h, v + a, 2); taruh(d, h); }
        else { uint32_t h; std::memcpy(&h, v + a, 4); taruh(d, uint16_t(h)); taruh(d + 256, uint16_t(h >> 16)); }
    }
    if (ubah) ++versi;
    return ubah;
}
void Clut::bentang(const GSTex0Reg &t, const GSTexaReg &texa, uint32_t *k, unsigned n) const
{
    const bool e = t.cpsm == GS_PSM_CT16 || t.cpsm == GS_PSM_CT16S; const unsigned dasar = (t.csa & (e ? 31u : 15u)) << 4;
    for (unsigned i = 0; i < n; ++i) {
        unsigned j = (dasar + i) & (e ? 511u : 255u);
        if (!e && t.csm == 0 && n == 256) j = std::min((i & 0xF0u) + dasar, 240u) + (i & 15u);
        if (e) k[i] = pakaiTexa(warna16(isi[j]), true, texa);
        else { k[i] = isi[j] | uint32_t(isi[j + 256]) << 16; if (t.cpsm == GS_PSM_CT24) k[i] = pakaiTexa(k[i], false, texa); }
    }
}
uint64_t sidik(const void *q, size_t n, uint64_t h)
{
    const uint8_t *p = static_cast<const uint8_t *>(q); constexpr uint64_t K = 0x9E3779B97F4A7C15ull;
    uint64_t a = h ^ n * K, b = h + K, c = ~h, d = h * K + 1, x[4];
    for (; n >= 32; n -= 32, p += 32) {
        std::memcpy(x, p, 32);
        a = (a ^ x[0]) * K; b = (b ^ x[1]) * K; c = (c ^ x[2]) * K; d = (d ^ x[3]) * K;
        a ^= a >> 32; b ^= b >> 32; c ^= c >> 32; d ^= d >> 32;
    }
    for (; n; --n) a = (a ^ *p++) * K;
    a = (a ^ (b << 1 | b >> 63)) * K; a = (a ^ (a >> 29) ^ c) * K; a = (a ^ (a >> 31) ^ d) * K; return a ^ a >> 32;
}
}
