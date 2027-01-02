// VU1 terjemahan statis (tools/vu_terjemah.py). Register VU menjadi variabel lokal C++ sehingga compiler
// menaruhnya di register NEON/SSE. Pecahan: bulat ke nol + denormal nol, sama seperti VU.
#pragma once
#include <cstdint>
#include <cstring>
#if defined(__aarch64__)
#include <arm_neon.h>
#else
#include <smmintrin.h>
#endif

typedef float V4 __attribute__((vector_size(16)));
typedef int32_t I4 __attribute__((vector_size(16)));
#define VI static inline __attribute__((always_inline))

struct KofVu {
    V4 *vf; int32_t *vi; V4 acc;  // vf dan vi menunjuk langsung ke VU1State: tanpa salin masuk dan keluar
    float q, qn, p, pn, i;
    int32_t cyc, qr, pr;          // waktu lokal; kapan Q/P baru terlihat
    uint32_t r, cw;               // R, clip kerja
    V4 mv[8]; int32_t mt[8]; int32_t md[8]; uint32_t mk;   // hasil FMAC tertunda 4 siklus; flag MAC baru dihitung saat dibaca (md 0 = sudah berupa flag)
    uint32_t kv[8]; int32_t kt[8]; uint32_t kk;   // clip tertunda 4 siklus
    uint32_t top, itop;
    uint8_t *mem; void *host;
};
enum : uint32_t { VU_SELESAI = 0x10000, VU_ASING = 0x20000 };  // | pc pasangan
using KofVuFn = uint32_t (*)(KofVu &, uint32_t);
struct KofVuKeping { uint16_t awal, n; uint64_t sidik; };
struct KofVuGambar { uint16_t awal, n, keping, jumlah; KofVuFn fn; };
extern const KofVuGambar g_vuGambar[]; extern const unsigned g_vuJumlah; extern const KofVuKeping g_vuKeping[];
void kofVuKick(KofVu &s, uint32_t alamat);
bool kofAsliPanggung(KofVu &s, V4 f2, V4 b0, V4 b1, V4 b2, V4 b3);    // kof_asli.cpp
bool kofAsliKulit(KofVu &s, V4 f2, V4 b0, V4 b1, V4 b2, V4 b3);

VI uint64_t kofVuSidik(const uint8_t *p, unsigned n)   // n pasangan
{
    uint64_t h = 0x9E3779B97F4A7C15ull ^ n;
    for (unsigned k = 0; k < n; ++k) { uint64_t w; std::memcpy(&w, p + k * 8, 8); h = (h ^ w) * 0x100000001B3ull; h ^= h >> 29; }
    return h;
}
VI V4 v1(float f) { return V4{f, f, f, f}; }
VI I4 topeng(int d) { return I4{d & 8 ? -1 : 0, d & 4 ? -1 : 0, d & 2 ? -1 : 0, d & 1 ? -1 : 0}; }
template <int D> VI V4 campur(V4 lama, V4 baru)
{
    if constexpr (D == 15) return baru;
    else return __builtin_shufflevector(lama, baru, D & 8 ? 4 : 0, D & 4 ? 5 : 1, D & 2 ? 6 : 2, D & 1 ? 7 : 3);
}
template <int K> VI V4 bc(V4 v) { return __builtin_shufflevector(v, v, K, K, K, K); }
// MAX/MINI. VU membandingkan pola bit; untuk bilangan biasa hasilnya sama dengan banding pecahan. Semua program VU1 game ini
// hanya memberinya bilangan biasa (diperiksa dengan KOF_VU_CEK: tidak ada denormal atau eksponen 255 di lajur yang dipakai).
#if defined(KOF_VU_CEK)
extern uint64_t g_vuCek[4];        // maks/mini: jumlah, aneh; akses memori: jumlah, melewati ujung
template <int D> VI void cekAngka(V4 a) { for (int k = 0; k < 4; ++k) if (D & 8 >> k) { const uint32_t x = uint32_t(((I4)a)[k]) & 0x7FFFFFFF; ++g_vuCek[0]; g_vuCek[1] += (x && x < 0x800000) || x > 0x7F7FFFFF; } }
#else
template <int D> VI void cekAngka(V4) {}
#endif
template <int D> VI V4 maks(V4 a, V4 b)
{
    cekAngka<D>(a); cekAngka<D>(b);
#if defined(__aarch64__)
    return (V4)vmaxq_f32((float32x4_t)a, (float32x4_t)b);
#else
    const I4 m = a > b; return (V4)(((I4)a & m) | ((I4)b & ~m));
#endif
}
template <int D> VI V4 mini(V4 a, V4 b)
{
    cekAngka<D>(a); cekAngka<D>(b);
#if defined(__aarch64__)
    return (V4)vminq_f32((float32x4_t)a, (float32x4_t)b);
#else
    const I4 m = a < b; return (V4)(((I4)a & m) | ((I4)b & ~m));
#endif
}
// Eksponen 255 adalah angka biasa di VU: jepit ke angka terbesar supaya tidak menjadi Inf/NaN.
VI V4 jepit(V4 a)
{
#if defined(__aarch64__)
    return (V4)vreinterpretq_f32_u32(vminq_u32(vreinterpretq_u32_s32(vminq_s32((int32x4_t)a, vdupq_n_s32(0x7F7FFFFF))), vdupq_n_u32(0xFF7FFFFFu)));
#else
    return (V4)_mm_min_epu32(_mm_min_epi32((__m128i)a, _mm_set1_epi32(0x7F7FFFFF)), _mm_set1_epi32(int(0xFF7FFFFFu)));
#endif
}
VI V4 mutlak(V4 a) { return (V4)((I4)a & 0x7FFFFFFF); }
VI V4 itof(V4 a, float k) { return __builtin_convertvector((I4)a, V4) * k; }
VI V4 ftoi(V4 a, float k)
{
#if defined(__aarch64__)
    return (V4)vcvtq_s32_f32((float32x4_t)(a * k));      // sudah jenuh dan memotong ke nol
#else
    const V4 x = a * k; const I4 lebih = x >= v1(2147483648.0f);
    return (V4)((I4)_mm_cvttps_epi32((__m128)x) ^ lebih);
#endif
}
VI V4 opm(V4 s, V4 t) { return __builtin_shufflevector(s, s, 1, 2, 0, 3) * __builtin_shufflevector(t, t, 2, 0, 1, 3); }   // w tidak dipakai (selalu campur<14>)
template <int D> VI uint32_t macf(V4 r)
{
    if constexpr (D == 8 || D == 4 || D == 2 || D == 1)      // satu lajur: cukup di register bilangan bulat
    {
        const uint32_t x = uint32_t(((I4)r)[D == 8 ? 0 : D == 4 ? 1 : D == 2 ? 2 : 3]);
        return (x >> 31) * (uint32_t(D) << 4) | uint32_t((x << 1) == 0) * uint32_t(D);
    }
    const I4 z = (I4)(r == V4{}) & I4{8, 4, 2, 1}, s = ((I4)r >> 31) & I4{0x80, 0x40, 0x20, 0x10};
    const I4 f = (z | s) & topeng(D);
#if defined(__aarch64__)
    return uint32_t(vaddvq_s32((int32x4_t)f));
#else
    const I4 g = f | __builtin_shufflevector(f, f, 2, 3, 0, 1); return uint32_t(g[0] | g[1]);
#endif
}
VI uint32_t klip(uint32_t cw, V4 s, V4 t)
{
    // Batas = |w|, paling kecil 0x7FFFFF (w denormal dianggap nol).
    const I4 W = (I4)__builtin_shufflevector(t, t, 3, 3, 3, 3) & 0x7FFFFFFF, K = W - W + 0x7FFFFF;
#if defined(__aarch64__)
    const I4 L = (I4)vmaxq_s32((int32x4_t)W, (int32x4_t)K);
#else
    const I4 L = (I4)_mm_max_epi32((__m128i)W, (__m128i)K);
#endif
    const I4 a = (I4)s > L, b = ((I4)s ^ (int32_t)0x80000000) > L;
    const I4 f = (a & I4{1, 4, 16, 0}) | (b & I4{2, 8, 32, 0});
#if defined(__aarch64__)
    const uint32_t x = uint32_t(vaddvq_s32((int32x4_t)f));
#else
    const I4 g = f | __builtin_shufflevector(f, f, 2, 3, 0, 1); const uint32_t x = uint32_t(g[0] | g[1]);
#endif
    return ((cw << 6) | x) & 0xFFFFFF;
}
VI void antre(uint32_t *v, int32_t *t, uint32_t &k, uint32_t x, int32_t siap) { k = (k + 1) & 7; v[k] = x; t[k] = siap; }
template <int D> VI void antrem(KofVu &s, V4 r, int32_t siap) { const uint32_t k = s.mk = (s.mk + 1) & 7; s.mv[k] = r; s.mt[k] = siap; s.md[k] = D; }
VI uint32_t macb(V4 r, int32_t d)
{
    if (!d) return uint32_t(((I4)r)[0]);
    const uint32_t f = macf<15>(r); return f & uint32_t(d | d << 4);
}
VI uint32_t lihatm(const KofVu &s, int32_t kini)
{
    uint32_t k = s.mk;
    for (unsigned j = 0; j < 7; ++j, k = (k - 1) & 7) if (s.mt[k] - kini <= 0) break;
    return macb(s.mv[k], s.md[k]);
}
VI uint32_t lihat(const uint32_t *v, const int32_t *t, uint32_t k, int32_t kini)
{
    for (unsigned j = 0; j < 7; ++j, k = (k - 1) & 7) if (t[k] - kini <= 0) return v[k];
    return v[k];
}
// Alamat = register (dibungkus 16 KB) + ofset tetap. Ofsetnya tidak ikut dibungkus supaya semua akses dari register yang sama
// memakai satu alamat dasar; memorinya diapit bantalan, jadi ofset yang melewati ujung tetap aman (dan tidak pernah terjadi: KOF_VU_CEK).
VI uint32_t alamatv(int32_t a, int o)
{
    const uint32_t x = (uint32_t(a) * 16u) & 0x3FF0u;
#if defined(KOF_VU_CEK)
    ++g_vuCek[2]; if (int32_t(x) + o * 16 < 0 || int32_t(x) + o * 16 > 0x3FF0) ++g_vuCek[3];
#endif
    return x;
}
#if defined(KOF_VU_CEK)
#define VU_DI(m, a, o) ((m) + ((alamatv(a, o) + (o) * 16) & 0x3FF0))
#else
#if defined(__aarch64__)
// Dasar disembunyikan dari compiler: tanpa ini ofset digabung ke indeks dan tiap akses menghitung alamatnya sendiri (3 instruksi).
VI uint8_t *vuDasar(const uint8_t *m, int32_t a) { uint8_t *d; __asm__("add %0, %1, %w2, uxtw #4" : "=r"(d) : "r"(m), "r"(uint32_t(a) & 0x3FFu)); return d; }
#define VU_DI(m, a, o) (vuDasar(m, a) + (o) * 16)
#else
#define VU_DI(m, a, o) ((m) + alamatv(a, o) + (o) * 16)
#endif
#endif
VI V4 muat(const uint8_t *m, int32_t a, int o) { V4 v; std::memcpy(&v, VU_DI(m, a, o), 16); return v; }
template <int D> VI void simpan(uint8_t *m, int32_t a, int o, V4 v)
{
    uint8_t *p = VU_DI(m, a, o);
#if defined(__aarch64__)
    // Sebagian lajur: tulis lajur itu saja, tanpa membaca isi lama.
    const int32x4_t x = (int32x4_t)v; int32_t *const q = reinterpret_cast<int32_t *>(p);
    if constexpr (D == 8) { vst1q_lane_s32(q, x, 0); return; }
    else if constexpr (D == 4) { vst1q_lane_s32(q + 1, x, 1); return; }
    else if constexpr (D == 2) { vst1q_lane_s32(q + 2, x, 2); return; }
    else if constexpr (D == 1) { vst1q_lane_s32(q + 3, x, 3); return; }
    else if constexpr (D == 12) { vst1_s32(q, vget_low_s32(x)); return; }
    else if constexpr (D == 14) { vst1_s32(q, vget_low_s32(x)); vst1q_lane_s32(q + 2, x, 2); return; }
#endif
    if constexpr (D != 15) { V4 o; std::memcpy(&o, p, 16); v = campur<D>(o, v); }
    std::memcpy(p, &v, 16);
}
VI int32_t muati(const uint8_t *m, int32_t a, int o, int k) { int16_t v; std::memcpy(&v, VU_DI(m, a, o) + k * 4, 2); return v; }
// 4 = tepat (1, 0, 0, 0); 3 = lajur y, z, w nol; 2 = lajur z, w nol; selain itu 0.
VI unsigned bobotNol(V4 w)
{
    uint64_t x[2];
#if defined(__aarch64__)
    x[0] = vgetq_lane_u64((uint64x2_t)w, 0); x[1] = vgetq_lane_u64((uint64x2_t)w, 1);
#else
    std::memcpy(x, &w, 16);
#endif
    return x[1] ? 0u : x[0] == 0x3F800000u ? 4u : x[0] >> 32 ? 2u : 3u;
}
VI V4 dari_int(int32_t x) { return (V4)I4{x, x, x, x}; }
VI int32_t i16(int32_t x) { return int16_t(x); }
VI float bagi(float a, float b)
{
    if (__builtin_expect(b == 0.0f, 0)) return __builtin_signbit(a) != __builtin_signbit(b) ? -3.40282347e38f : 3.40282347e38f;
    return a / b;
}
VI float akar(float a) { return __builtin_sqrtf(__builtin_fabsf(a)); }
VI float bagi_akar(float a, float b)
{
    const float d = akar(b);
    return d != 0.0f ? a / d : (__builtin_signbit(a) ? -3.40282347e38f : 3.40282347e38f);
}
VI float efu(int op, V4 s, int k)
{
    const float x = s[0], y = s[1], z = s[2], v = s[k];
    switch (op) {
    case 0x70: return x * x + y * y + z * z;
    case 0x71: { const float d = x * x + y * y + z * z; return d != 0 ? 1.0f / d : d; }
    case 0x72: return __builtin_sqrtf(x * x + y * y + z * z);
    case 0x73: { const float d = __builtin_sqrtf(x * x + y * y + z * z); return d != 0 ? 1.0f / d : d; }
    case 0x76: return s[0] + s[1] + s[2] + s[3];
    case 0x77: { const float d = akar(v); return d != 0 ? 1.0f / d : d; }
    case 0x78: return akar(v);
    case 0x7A: return v != 0 ? 1.0f / v : v;
    }
    return 0;
}
