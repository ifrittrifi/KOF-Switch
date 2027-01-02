// Dua program VU1 terberat (karakter bertulang dan panggung) dikerjakan langsung di CPU hanya sampai koordinat klip, lalu segitiganya
// diserahkan ke GPU dengan w asli. Yang tidak lagi dikerjakan CPU: pemotongan segitiga di tepi layar, pembagian perspektif,
// penyusunan paket GIF, dan pembongkaran paket itu di thread GS.
//   true  = kumpulan ini sudah digambar (pemanggil meloncat ke akhir program)
//   false = susunannya di luar yang dikenal; kode VU terjemahan berjalan seperti biasa
#include "kof_vu.h"
#include "kof_asli.h"
#include "runtime/ps2_memory.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

std::atomic<bool> g_asliBoleh{false};
KofAsliHitung g_asli;
void laporAsli()
{
    std::printf("[klip] %llu kumpulan, %llu titik, %llu di luar layar; lewat VU:", (unsigned long long)g_asli.kumpulan, (unsigned long long)g_asli.titik, (unsigned long long)g_asli.luar);
    for (int i = 0; i < 16; ++i) if (g_asli.tolak[i]) std::printf(" %d=%llu", i, (unsigned long long)g_asli.tolak[i]);
    std::printf("\n");
}
void kofAsliKirim(const uint8_t *d, uint32_t n);

namespace {
VI int32_t kata(const uint8_t *m, uint32_t q, int k) { int32_t v; std::memcpy(&v, m + (q & 0x3FF) * 16 + k * 4, 4); return v; }
VI V4 qw(const uint8_t *m, uint32_t q) { V4 v; std::memcpy(&v, m + (q & 0x3FF) * 16, 16); return v; }
VI V4 nolW(V4 v) { return campur<14>(V4{0, 0, 0, 0}, v); }
bool tolak(unsigned k) { ++g_asli.tolak[k]; return false; }

alignas(16) uint8_t g_pkt[32 + 1100 * 32 + 3300 * 2 + 16];

struct Atur {
    V4 f2, b0, b1, b2, b3;      // geser layar; baris matriks -> klip
    V4 kx, ka;                  // bidang potong: (x, y, zA + zB w) dibandingkan dengan w
    V4 tag; bool kabut; float ka0, kb0;
};
// Konstanta yang sama untuk kedua program; false bila paketnya bukan strip {ST, RGBAQ, XYZF2/XYZ2}.
bool siap(const KofVu &s, Atur &a)
{
    const uint8_t *m = s.mem; a.tag = qw(m, 1018); uint32_t t[4]; std::memcpy(t, &a.tag, 16);
    const uint32_t prim = t[1] >> 15 & 0x7FF;
    if ((t[1] >> 28) != 3 || (t[1] >> 26 & 3) != 0 || !(t[1] >> 14 & 1) || (t[2] & 0xFFF & ~0x100u) != 0x412 || (prim & 7) != 4 || !(prim & 8) || (prim & 0x100)) return tolak(0);
    a.kabut = (t[2] & 0xF00) == 0x400;
    const V4 c21 = jepit(qw(m, 1021)), c22 = jepit(qw(m, 1022)), c14 = jepit(qw(m, 1014));
    a.kx = V4{c21[1], c22[1], 0, 0}; a.ka = V4{0, 0, c21[2], 0}; a.kx[2] = c22[2];
    a.ka0 = c14[3]; a.kb0 = c14[2];
    return true;
}
struct Titik { V4 p; float s, t; uint32_t warna, kabut; };
static_assert(sizeof(Titik) == 32);

// Kode luar: bit per bidang potong yang dilanggar, sama dengan perintah CLIP pada VU.
VI unsigned luar(V4 c, const Atur &a)
{
    const V4 w = __builtin_shufflevector(c, c, 3, 3, 3, 3), v = __builtin_shufflevector(c, c, 0, 1, 3, 3) * a.kx + a.ka, k = mutlak(w);
    const I4 l = (v > k), n = (v < -k);
#if defined(__aarch64__)
    const int16x4_t x = vmovn_s32((int32x4_t)l), y = vmovn_s32((int32x4_t)n); static const int16_t bit[8] = {1, 2, 4, 0, 8, 16, 32, 0};
    return unsigned(vaddvq_s16(vandq_s16(vcombine_s16(x, y), vld1q_s16(bit))));
#else
    return unsigned(_mm_movemask_ps((__m128)l) & 7) | unsigned(_mm_movemask_ps((__m128)n) & 7) << 3;
#endif
}
VI uint32_t warnaInt(V4 c) { const I4 i = (I4)ftoi(c, 1.0f); return uint32_t(i[0] & 255) | uint32_t(i[1] & 255) << 8 | uint32_t(i[2] & 255) << 16 | uint32_t(i[3] & 255) << 24; }

// Strip -> daftar segitiga. balik: -1 tanpa buang muka; selain itu muka dengan tanda ini (0/1) pada titik genap dibuang.
void kirim(const Atur &a, Titik *t, const uint8_t *o, unsigned n, int balik)
{
    uint16_t *const ix0 = reinterpret_cast<uint16_t *>(reinterpret_cast<uint8_t *>(t) + n * 32), *ix = ix0;
    V4 lo{1e9f, 1e9f, 0, 0}, hi{-1e9f, -1e9f, 0, 0}; bool penuh = false;
    V4 P0 = t[0].p, P1 = t[1].p;
    auto rotasi = [](V4 v) { return __builtin_shufflevector(v, v, 1, 3, 0, 0); };        // {y, w, x}: silang atas lajur x, y, w
    auto rotasi2 = [](V4 v) { return __builtin_shufflevector(v, v, 3, 0, 1, 1); };       // {w, x, y}
    for (unsigned i = 2; i < n; ++i) {
        const V4 P2 = t[i].p;
        if (!(o[i - 2] & o[i - 1] & o[i])) {
            bool buang = false;
            if (balik >= 0) {
                const V4 d = (rotasi(P0) * rotasi2(P1) - rotasi2(P0) * rotasi(P1)) * __builtin_shufflevector(P2, P2, 0, 1, 3, 3);
                buang = (d[0] + d[1] + d[2] > 0.0f) == (((balik ^ int(i)) & 1) != 0);
            }
            if (!buang) {
                ix[0] = uint16_t(i - 2); ix[1] = uint16_t(i - 1); ix[2] = uint16_t(i); ix += 3;
                penuh |= ((o[i - 2] | o[i - 1] | o[i]) & 0x24) != 0;
            }
        }
        P0 = P1; P1 = P2;
    }
    g_asli.titik += n;
#ifndef SWITCH
    if (++g_asli.kumpulan % 20000 == 0) laporAsli();
#else
    ++g_asli.kumpulan;
#endif
    if (ix == ix0) return;
    if (!penuh) for (unsigned i = 0; i < n; ++i) { const V4 v = t[i].p * v1(1.0f / std::max(t[i].p[3], 1e-6f)); lo = (V4)(((I4)v & (v < lo)) | ((I4)lo & ~(v < lo))); hi = (V4)(((I4)v & (v > hi)) | ((I4)hi & ~(v > hi))); }
    else { lo = V4{-1e6f, -1e6f, 0, 0}; hi = V4{1e6f, 1e6f, 0, 0}; }
    uint32_t h[8]; uint32_t g[4]; std::memcpy(g, &a.tag, 16);
    h[0] = 0x8000; h[1] = g[1]; h[2] = KOF_ASLI_TANDA; h[3] = n | uint32_t(ix - ix0) << 16; std::memcpy(h + 4, &lo, 8); std::memcpy(h + 6, &hi, 8);
    std::memcpy(g_pkt, h, 32);
    kofAsliKirim(g_pkt, uint32_t((reinterpret_cast<uint8_t *>(ix) - g_pkt + 15) & ~15));
}
// Kabut: F = jepit(f2.w + (w - a) * b, f2.w, 255), dipotong ke bilangan bulat.
VI uint32_t kabut(const Atur &a, float w) { return uint32_t(std::min(std::max(a.f2[3] + (w - a.ka0) * a.kb0, a.f2[3]), 255.0f)); }
}

// Panggung: posisi, ST, warna bulat; 4 qword per titik.
bool kofAsliPanggung(KofVu &s, V4 f2, V4 b0, V4 b1, V4 b2, V4 b3)
{
    if (!g_asliBoleh.load(std::memory_order_relaxed)) return false;
    const uint8_t *m = s.mem; const uint32_t jalur = uint32_t(kata(m, 1023, 1)) & 0x7FF, top = s.top & 0x3FF, n = s.itop & 0x3FF;
    if (kata(m, 980, 3) & 0xFFFF) return tolak(1);
    if (std::fabs(qw(m, 1020)[3]) >= 1.17549435e-38f) return tolak(2);
    if (jalur != 0x1B2 && jalur != 0x3FF) return tolak(3);
    if (n < 3 || top + n * 4 > 1024) return tolak(4);
    Atur a; if (!siap(s, a)) return false;
    a.f2 = f2; const bool klip = jalur == 0x3FF;
    b0 = campur<2>(b0, V4{0, 0, 0, 0}); b1 = campur<2>(b1, V4{0, 0, 0, 0}); b3 = jepit(b3);
    const V4 mat = jepit(qw(m, 1019)), g = campur<1>(f2 - V4{1.0f / 32, 1.0f / 32, 0, 0}, V4{0, 0, 0, 1}), f2z = campur<1>(g, V4{0, 0, 0, 0});
    Titik *t = reinterpret_cast<Titik *>(g_pkt + 32); alignas(16) uint8_t o[1100]; const uint8_t *p = m + top * 16;
    unsigned semua = 63;
    for (unsigned i = 0; i < n; ++i, p += 64) {
        V4 x; I4 w; std::memcpy(&x, p, 16); std::memcpy(&w, p + 32, 16); x = jepit(x);
        const V4 c = b3 + b0 * bc<0>(x) + b1 * bc<1>(x) + b2 * bc<2>(x);
        o[i] = uint8_t(luar(c, a)); semua &= o[i];
        t[i].p = c + f2z * bc<3>(c);
        std::memcpy(&t[i].s, p + 16, 8);
        t[i].warna = warnaInt(itof((V4)w, 1.0f) * mat);
        t[i].kabut = klip ? kabut(a, c[3]) : 254u;
    }
    if (semua) { ++g_asli.luar; return true; }
    const int32_t i7 = (int16_t(kata(m, 1023, 2)) + 32736) | 32736;
    // bit 15 (ADC) untuk tanda 0 dan 1 pada titik genap; titik ganjil terbalik
    const bool z = (i7 & 0x8000) != 0, u = ((i7 + 32) & 0x8000) != 0;
    if (z == u) return tolak(5);
    kirim(a, t, o, n, u ? 1 : 0);
    return true;
}

// Karakter: posisi, ST, warna, normal, {tulang, bobot}; 5 qword per titik. Cahaya searah dan sekitar dari daftar di 980.
bool kofAsliKulit(KofVu &s, V4 f2, V4 b0, V4 b1, V4 b2, V4 b3)
{
    if (!g_asliBoleh.load(std::memory_order_relaxed)) return false;
    const uint8_t *m = s.mem; const uint32_t jalur = uint32_t(kata(m, 1023, 1)) & 0x7FF, top = s.top & 0x3FF, n = s.itop & 0x3FF;
    if (!(kata(m, 980, 3) & 0xFFFF)) return tolak(6);
    const V4 c20 = jepit(qw(m, 1020));
    if (std::fabs(c20[3]) >= 1.17549435e-38f) return tolak(7);
    if (jalur != 0x200 && jalur != 0x2BA) return tolak(8);
    if (n < 3 || top + n * 5 > 1024) return tolak(9);
    Atur a; if (!siap(s, a)) return false;
    a.f2 = f2; const bool klip = jalur == 0x2BA;
    // cahaya: sampai 4 searah, disusun per sumbu supaya keempatnya dihitung sekaligus
    V4 LX{}, LY{}, LZ{}, LC[4]{}, sekitar{}; int nl = 0;
    const V4 M0 = jepit(qw(m, 976)), M1 = jepit(qw(m, 977)), M2 = jepit(qw(m, 978)), M3 = jepit(qw(m, 979));
    for (uint32_t q = 980, k = 0;; ++k) {
        if (k > 16 || q > 1006) return tolak(10);
        const int jenis = int16_t(kata(m, q, 3)); const V4 w = jepit(qw(m, q));
        if (jenis == 2) { sekitar = sekitar + nolW(w * bc<0>(c20)); q += 1; }
        else if (jenis == 1) {
            if (nl == 4) return tolak(11);
            const V4 d = jepit(qw(m, q + 1)), L = (M0 * bc<0>(d) + M1 * bc<1>(d) + M2 * bc<2>(d)) * v1(-M3[3]);
            LX[nl] = L[0]; LY[nl] = L[1]; LZ[nl] = L[2]; LC[nl++] = nolW(w * bc<2>(c20)); q += 2;
        } else if (jenis == 128 || jenis == 129 || jenis == 130) return tolak(12);
        else break;
    }
    b0 = campur<2>(b0, V4{0, 0, 0, 0}); b1 = campur<2>(b1, V4{0, 0, 0, 0}); b3 = jepit(b3);
    const V4 mat = jepit(qw(m, 1019)), g = campur<1>(f2 - V4{1.0f / 32, 1.0f / 32, 0, 0}, V4{0, 0, 0, 1}), f2z = campur<1>(g, V4{0, 0, 0, 0}), nol{}, maks255 = v1(255.0f);
    Titik *t = reinterpret_cast<Titik *>(g_pkt + 32); alignas(16) uint8_t o[1100]; const uint8_t *p = m + top * 16;
    unsigned semua = 63;
    for (unsigned i = 0; i < n; ++i, p += 80) {
        V4 x, no, b; I4 w; std::memcpy(&x, p, 16); std::memcpy(&w, p + 32, 16); std::memcpy(&no, p + 48, 16); std::memcpy(&b, p + 64, 16); x = jepit(x); b = jepit(b);
        int16_t it[8]; std::memcpy(it, p + 64, 16);
        auto baris = [&](int k, int r) { return jepit(qw(m, uint32_t(it[k * 2] + 696 + r))); };
        V4 r0, r1, r2, r3; const unsigned bobot = bobotNol(b);
        if (bobot == 4) { r0 = baris(0, 0); r1 = baris(0, 1); r2 = baris(0, 2); r3 = baris(0, 3); }
        else {
            r0 = baris(0, 0) * bc<0>(b); r1 = baris(0, 1) * bc<0>(b); r2 = baris(0, 2) * bc<0>(b); r3 = baris(0, 3) * bc<0>(b);
            const int nb = bobot == 3 ? 1 : bobot == 2 ? 2 : 4;
            for (int k = 1; k < nb; ++k) { const V4 bk = v1(b[k]); r0 = r0 + baris(k, 0) * bk; r1 = r1 + baris(k, 1) * bk; r2 = r2 + baris(k, 2) * bk; r3 = r3 + baris(k, 3) * bk; }
        }
        x = r3 + r0 * bc<0>(x) + r1 * bc<1>(x) + r2 * bc<2>(x);
        no = itof(no, 1.0f / 128.0f); no = r0 * bc<0>(no) + r1 * bc<1>(no) + r2 * bc<2>(no);
        const V4 l = maks<15>(LX * bc<0>(no) + LY * bc<1>(no) + LZ * bc<2>(no), nol);
        V4 c = itof((V4)w, 1.0f) + sekitar + LC[0] * bc<0>(l) + LC[1] * bc<1>(l);
        if (nl > 2) c = c + LC[2] * bc<2>(l) + LC[3] * bc<3>(l);
        t[i].warna = warnaInt(mini<15>(c, maks255) * mat);
        const V4 h = b3 + b0 * bc<0>(x) + b1 * bc<1>(x) + b2 * bc<2>(x);
        o[i] = uint8_t(klip ? luar(h, a) : h[3] <= 0.0f ? 0x24 : 0); semua &= o[i];
        t[i].p = h + f2z * bc<3>(h);
        std::memcpy(&t[i].s, p + 16, 8);
        t[i].kabut = klip ? kabut(a, h[3]) : 0u;
    }
    if (semua) { ++g_asli.luar; return true; }
    kirim(a, t, o, n, -1);
    return true;
}
