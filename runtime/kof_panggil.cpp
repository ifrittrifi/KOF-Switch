#include "kof_panggil.h"
int g_kofSisa = kKofJatah;
int g_kofDalam = 0;
#include <atomic>
std::atomic<uint64_t> g_kofVsync{0};   // vsync tamu, diisi EeScheduler::completeVSync
// Simulasi: KOF_LEWATI=detik -> sebelum detik itu gambar tidak digambar dan waktu nyata tidak ditunggu.
#ifdef SWITCH
bool kofLewati() { return false; }
bool kofLewatiPada(uint64_t) { return false; }
bool kofTurbo() { return false; }
#else
#include <cstdlib>
bool kofLewatiPada(uint64_t v)
{
    static const uint64_t batas = std::getenv("KOF_LEWATI") ? uint64_t(std::atof(std::getenv("KOF_LEWATI")) * 60) : 0;
    // KOF_HANYA=detik: di antara potret hanya 4 frame terakhir sebelum kelipatan detik itu yang digambar.
    static const uint64_t hanya = std::getenv("KOF_HANYA") ? uint64_t(std::atof(std::getenv("KOF_HANYA")) * 60) : 0;
    static const uint64_t lebar = std::getenv("KOF_LEBAR") ? std::strtoull(std::getenv("KOF_LEBAR"), nullptr, 10) : 4;
    return v < batas || (hanya && v % hanya < hanya - lebar);
}
bool kofLewati() { return kofLewatiPada(g_kofVsync.load(std::memory_order_relaxed)); }
bool kofTurbo() { static const bool t = std::getenv("KOF_TURBO") != nullptr; static const bool nyata = std::getenv("KOF_NYATA") != nullptr;   // uji waktu nyata tanpa menggambar
    return !nyata && (t || kofLewati()); }
#endif

#ifndef SWITCH
// KOF_CEKSP=1: setiap panggilan lewat register diperiksa, sp harus kembali seperti semula.
#include <cstdio>
#include <cstdlib>
#include <vector>
static std::vector<PS2Runtime::RecompiledFunction> s_asli;
static void cekSp(uint8_t *m, R5900Context *c, PS2Runtime *rt)
{
    const uint32_t t = c->pc, ra = GPR_U32(c, 31), sp = GPR_U32(c, 29);
    const uint32_t s0 = GPR_U32(c, 16), s1 = GPR_U32(c, 17), s2 = GPR_U32(c, 18);
    static const bool rinci = std::getenv("KOF_CEKSP")[0] == '2';
    if (rinci) std::fprintf(stderr, "[masuk] %x ra %x sp %x\n", t, ra, sp);
    s_asli[(t - g_ps2RecompiledFunctionTableBase) >> 2](m, c, rt);
    if (rinci) std::fprintf(stderr, "[keluar] %x pc %x sp %x\n", t, c->pc, GPR_U32(c, 29));
    static int n = 0;
    if (c->pc == ra && (GPR_U32(c, 29) != sp || GPR_U32(c, 16) != s0 || GPR_U32(c, 17) != s1 || GPR_U32(c, 18) != s2) && n < 40) {
        ++n;
        std::fprintf(stderr, "[ceksp] fungsi %x ra %x sp %x->%x s0 %x->%x s1 %x->%x\n", t, ra, sp, GPR_U32(c, 29), s0, GPR_U32(c, 16), s1, GPR_U32(c, 17));
    }
}
void kofPasangCekSp()
{
    if (!std::getenv("KOF_CEKSP")) return;
    s_asli.assign(g_ps2RecompiledFunctionTable, g_ps2RecompiledFunctionTable + g_ps2RecompiledFunctionTableSlotCount);
    for (uint32_t i = 0; i < g_ps2RecompiledFunctionTableSlotCount; ++i)
        if (s_asli[i]) g_ps2RecompiledFunctionTable[i] = cekSp;
}
#endif
