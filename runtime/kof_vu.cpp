// Penghubung VU1Interpreter <-> program VU terjemahan. Bila ada titik masuk yang belum diterjemahkan,
// interpreter lama melanjutkan dari pc yang sama, jadi hasil tetap benar dan alamatnya dicatat ke log.
#include "kof_vu.h"
#include "runtime/ps2_vu1.h"
#include "runtime/ps2_memory.h"
#include "runtime/gs/ps2_gif_arbiter.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <vector>
#include <string>
#include <atomic>
extern std::atomic<uint64_t> g_kofVsync;

#if defined(__aarch64__)
#include <arm_acle.h>
#define KOF_CRC(a, x) __crc32cd(a, x)
#else
#include <nmmintrin.h>
#define KOF_CRC(a, x) uint32_t(_mm_crc32_u64(a, x))
#endif

#ifdef KOF_UJI_VU
void kofVuAktif(const uint32_t *x, unsigned n);
#endif
namespace {
KofVu g_v;
struct Slot { uint16_t n = 0; uint64_t sidik = 0; };
Slot g_slot[2048];                       // unggahan MPG terakhir per alamat pasangan
const KofVuGambar *g_aktif[8]; unsigned g_nAktif = 0; bool g_kotor = true;
std::unordered_multimap<uint64_t, const KofVuGambar *> g_kepala;
// Awal potongan yang terisi, satu bit per alamat, dan sidik gabungannya. Game menukar program berkali-kali per frame, jadi
// susunan yang pernah ditemui diambil dari peta, bukan dicari ulang di 2048 alamat.
uint64_t g_isi[32], g_susunan = 0;
struct Susunan { const KofVuGambar *aktif[8]; unsigned n; };
std::unordered_map<uint64_t, Susunan> g_kenal;
uint64_t campurSlot(unsigned a, const Slot &s) { uint64_t h = (s.sidik ^ uint64_t(a) << 48 ^ s.n) * 0x9E3779B97F4A7C15ull; return h ^ h >> 29; }
void kosongkan(unsigned a) { if (!g_slot[a].n) return; g_susunan -= campurSlot(a, g_slot[a]); g_slot[a].n = 0; g_isi[a >> 6] &= ~(1ull << (a & 63)); }
void isikan(unsigned a, uint16_t n, uint64_t sidik) { g_slot[a] = {n, sidik}; g_susunan += campurSlot(a, g_slot[a]); g_isi[a >> 6] |= 1ull << (a & 63); }
template <class F> void tiapIsi(unsigned dari, unsigned sampai, F f)          // [dari, sampai)
{
    for (unsigned k = dari >> 6; k < 32 && k * 64 < sampai; ++k) {
        uint64_t b = g_isi[k]; if (k == dari >> 6) b &= ~0ull << (dari & 63);
        for (; b; b &= b - 1) { const unsigned a = k * 64 + unsigned(__builtin_ctzll(b)); if (a >= sampai) return; f(a); }
    }
}
#if !defined(__aarch64__)
__attribute__((target("sse4.2")))
#endif
uint64_t sidikKode(const uint8_t *p, unsigned n)   // sidik lambat (dipakai tabel) lewat sidik CRC yang murah
{
    uint32_t a = 0x9E3779B9u, b = 0x85EBCA6Bu; const unsigned n0 = n; const uint8_t *q = p;
    for (; n >= 2; n -= 2, q += 16) { uint64_t x[2]; std::memcpy(x, q, 16); a = KOF_CRC(a, x[0]); b = KOF_CRC(b, x[1] ^ x[0] << 1); }
    if (n) { uint64_t x; std::memcpy(&x, q, 8); a = KOF_CRC(a, x); }
    static std::unordered_map<uint64_t, uint64_t> peta;
    const uint64_t k = (uint64_t(a) << 32 | b) + n0 * 0x9E3779B97F4A7C15ull;
    auto [i, baru] = peta.try_emplace(k, 0); if (baru) i->second = kofVuSidik(p, n0);
    return i->second;
}

void cariGambar()
{
    if (g_kepala.empty())
        for (unsigned i = 0; i < g_vuJumlah; ++i) g_kepala.emplace(g_vuKeping[g_vuGambar[i].keping].sidik, &g_vuGambar[i]);
    g_kotor = false;
    if (auto i = g_kenal.find(g_susunan); i != g_kenal.end()) { g_nAktif = i->second.n; std::memcpy(g_aktif, i->second.aktif, sizeof g_aktif); return; }
    g_nAktif = 0;
    for (unsigned a = 0; a < 2048; ++a) {
        if (!g_slot[a].n) continue;
        const KofVuGambar *pilih = nullptr;
        auto [b, e] = g_kepala.equal_range(g_slot[a].sidik);
        for (; b != e; ++b) {
            const KofVuGambar *g = b->second; bool cocok = g->awal == a;
            for (unsigned k = 0; cocok && k < g->jumlah; ++k) {
                const KofVuKeping &p = g_vuKeping[g->keping + k];
                cocok = g_slot[p.awal].n == p.n && g_slot[p.awal].sidik == p.sidik;
            }
            if (cocok && (!pilih || g->n > pilih->n)) pilih = g;   // paling panjang = paling lengkap
        }
        if (pilih && g_nAktif < 8) { g_aktif[g_nAktif++] = pilih; a += pilih->n - 1; }
    }
    Susunan &k = g_kenal[g_susunan]; k.n = g_nAktif; std::memcpy(k.aktif, g_aktif, sizeof g_aktif);
}
}

// true = kode yang diunggah persis sama dengan yang sudah terpasang, jadi tidak ada yang perlu dikerjakan.
bool kofVuSama(uint32_t alamatByte, const uint8_t *kode, const uint8_t *data, uint32_t byte)
{
    return g_slot[alamatByte / 8].n == byte / 8 && std::memcmp(kode + alamatByte, data, byte) == 0;
}

void kofVuUnggah(uint32_t alamatByte, const uint8_t *data, uint32_t byte)
{
    const unsigned a = alamatByte / 8, n = byte / 8;
    const uint64_t s = sidikKode(data, n);
    if (g_slot[a].n == n && g_slot[a].sidik == s) return;
    tiapIsi(a, std::min(a + n, 2048u), [](unsigned i) { kosongkan(i); });        // yang tertimpa tidak utuh lagi
    tiapIsi(a > 255 ? a - 255 : 0, a, [&](unsigned i) { if (i + g_slot[i].n > a) kosongkan(i); });
    isikan(a, uint16_t(n), s); g_kotor = true;
}

static PS2Memory *g_mem = nullptr;
extern int g_kofRekam;                   // KOF_VUCEK: rekam paket untuk dibandingkan
extern std::vector<uint8_t> g_kofPaketB;
void kofVuKick(KofVu &s, uint32_t alamat)
{
    // Ukur paket GIF langsung di memori VU, kirim tanpa salinan bila tidak melipat.
    uint32_t a = (alamat * 16u) & 0x3FF0u, byte = 0;
    for (;;) {
        uint64_t tag; std::memcpy(&tag, s.mem + ((a + byte) & 0x3FF0u), 8);
        const uint32_t nloop = tag & 0x7FFF, fmt = (tag >> 58) & 3; uint32_t nreg = (tag >> 60) & 15; if (!nreg) nreg = 16;
        byte += 16 + (fmt == 0 ? nloop * nreg * 16 : fmt == 1 ? ((nloop * nreg + 1) & ~1u) * 8 : nloop * 16);
        if ((tag >> 15) & 1) break;
        if (byte > 0x4000) return;
    }
    if (byte > 0x4000) return;
    if (g_kofRekam) for (uint32_t i = 0; i < byte; ++i) g_kofPaketB.push_back(s.mem[(a + i) & 0x3FFF]);
    if (a + byte <= 0x4000) { g_mem->submitGifPacket(GifPathId::Path1, s.mem + a, byte); return; }
    static uint8_t t[0x4000]; const uint32_t x = 0x4000 - a;
    std::memcpy(t, s.mem + a, x); std::memcpy(t + x, s.mem, byte - x);
    g_mem->submitGifPacket(GifPathId::Path1, t, byte);
}

void kofAsliKirim(const uint8_t *d, uint32_t n) { g_mem->submitGifPacket(GifPathId::Path1, d, n); }

// true = program selesai; false = interpreter meneruskan dari st.pc
bool kofVuJalan(VU1State &st, uint8_t *mem, PS2Memory *memory)
{
    if (g_kotor) cariGambar();
    if (!g_nAktif) return false;
    g_mem = memory;
    KofVu &s = g_v;
#ifndef SWITCH
    // KOF_VUREKAM=berkas:vsync : simpan masukan semua program VU pada vsync itu untuk tools/uji_vu.cpp
    static const char *rk = std::getenv("KOF_VUREKAM");
    if (rk && g_kofVsync.load(std::memory_order_relaxed) == std::strtoull(std::strrchr(rk, ':') + 1, nullptr, 10)) {
        static FILE *f = std::fopen(std::string(rk, size_t(std::strrchr(rk, ':') - rk)).c_str(), "wb");
        uint32_t n = g_nAktif; std::fwrite(&n, 4, 1, f);
        for (unsigned i = 0; i < g_nAktif; ++i) { const uint32_t x = uint32_t(g_aktif[i] - g_vuGambar); std::fwrite(&x, 4, 1, f); }
        std::fwrite(&st, 664, 1, f); std::fwrite(mem, 1, 0x4000, f); std::fflush(f);
    }
#endif
    static_assert(alignof(VU1State) >= 16); s.vf = reinterpret_cast<V4 *>(&st.vf[0][0]); s.vi = reinterpret_cast<int32_t *>(&st.vi[0]); std::memcpy(&s.acc, st.acc, 16);
    s.q = s.qn = st.q; s.p = s.pn = st.p; s.i = st.i; s.r = st.r; s.cw = st.clip; s.cyc = s.qr = s.pr = 0;
    for (int k = 0; k < 8; ++k) { s.mv[k] = dari_int(int32_t(st.mac)); s.md[k] = 0; s.mt[k] = 0; s.kv[k] = st.clip; s.kt[k] = 0; }
    s.top = st.top; s.itop = st.itop; s.mem = mem;
    uint32_t pc = st.pc / 8, h; bool selesai = false;
    for (;;) {
        const KofVuGambar *g = nullptr;
        for (unsigned i = 0; i < g_nAktif; ++i) if (pc - g_aktif[i]->awal < g_aktif[i]->n) { g = g_aktif[i]; break; }
        if (!g) break;
        h = g->fn(s, pc);
        const uint32_t npc = h & 0x7FF;
        if (h & VU_SELESAI) { pc = npc; selesai = true; break; }
        if (npc - g->awal < g->n && npc == pc) break;            // titik masuk tidak dikenal
        pc = npc;
        bool lagi = false;
        for (unsigned i = 0; i < g_nAktif; ++i) lagi |= g_aktif[i] != g && pc - g_aktif[i]->awal < g_aktif[i]->n;
        if (!lagi) break;
    }
    if (!selesai) {
        static std::unordered_map<uint32_t, int> dilaporkan;
        if (dilaporkan[pc]++ == 0) {
            std::fprintf(stderr, "\n[vu] titik masuk belum diterjemahkan: %x (mulai %x) aktif:", pc, st.pc / 8);
            for (unsigned i = 0; i < g_nAktif; ++i) std::fprintf(stderr, " g%d@%x+%x", int(g_aktif[i] - g_vuGambar), g_aktif[i]->awal, g_aktif[i]->n);
            std::fprintf(stderr, " slot:");
            for (unsigned a = 0; a < 2048; ++a) if (g_slot[a].n) std::fprintf(stderr, " %x+%x", a, g_slot[a].n);
            std::fprintf(stderr, "\n");
        }
    }
    std::memcpy(st.acc, &s.acc, 16);
    st.q = s.qn; st.p = s.pn; st.i = s.i; st.clip = s.cw; st.mac = macb(s.mv[s.mk], s.md[s.mk]); st.pc = pc * 8;
    return selesai;
}

#ifdef KOF_UJI_VU
void kofVuAktif(const uint32_t *x, unsigned n) { g_nAktif = n; g_kotor = false; for (unsigned i = 0; i < n; ++i) g_aktif[i] = &g_vuGambar[x[i]]; }
#endif
