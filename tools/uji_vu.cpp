// Ukur dan bandingkan program VU terjemahan memakai rekaman KOF_VUREKAM.
//   c++ -DKOF_UJI_VU ... uji_vu.cpp ../runtime/kof_vu.cpp ../runtime/kof_asli.cpp <genvu>/*.cpp ; uji_vu REKAMAN [ulang]   -> sidik hasil dan waktu (ASLI=1: lewat kof_asli.cpp)
#include "kof_vu.h"
#include "runtime/ps2_vu1.h"
#include "runtime/ps2_memory.h"
#include <atomic>
#include <cfenv>
#include <immintrin.h>
#include <chrono>
#include <cstdio>
#include <vector>
#include <cstdlib>
std::atomic<uint64_t> g_kofVsync{0}; int g_kofRekam = 0; std::vector<uint8_t> g_kofPaketB;
void kofVuAktif(const uint32_t *x, unsigned n);
bool kofVuJalan(VU1State &st, uint8_t *mem, PS2Memory *memory);
static uint64_t g_h = 0xcbf29ce484222325ull; static bool g_sidik = true; static uint64_t g_paket = 0;
static FILE *g_f = std::getenv("TULIS") ? std::fopen(std::getenv("TULIS"), "wb") : nullptr;
static void sidik(const void *p, size_t n) { if (g_f) std::fwrite(p, 1, n, g_f); const uint8_t *b = (const uint8_t *)p; for (size_t i = 0; i < n; ++i) g_h = (g_h ^ b[i]) * 0x100000001b3ull; }
void PS2Memory::submitGifPacket(GifPathId, const uint8_t *d, uint32_t n, bool, bool) { g_paket += n; if (g_sidik) { sidik(d, n); } }
#if defined(KOF_VU_CEK)
uint64_t g_vuCek[4];
#endif
static constexpr size_t kRekamSt = 664;   // VU1State tanpa bantalan perataan
#include "kof_asli.h"
#include <cstdlib>
int main(int c, char **v)
{ g_asliBoleh = std::getenv("ASLI") != nullptr;
    struct R { std::vector<uint32_t> a; VU1State st; std::vector<uint8_t> m; }; std::vector<R> r; FILE *f = std::fopen(v[1], "rb"); uint32_t n;
    while (std::fread(&n, 4, 1, f) == 1) { R x; x.a.resize(n); x.m.resize(0x4000); if (std::fread(x.a.data(), 4, n, f) != n || std::fread(&x.st, kRekamSt, 1, f) != 1 || std::fread(x.m.data(), 1, 0x4000, f) != 0x4000) break; r.push_back(x); }
    const int ulang = c > 2 ? std::atoi(v[2]) : 1; std::fesetround(FE_TOWARDZERO); _mm_setcsr(_mm_getcsr()|0x8040); alignas(16) static uint8_t bantal[0xC000]; uint8_t *const m = bantal + 0x4000;      // diapit bantalan, lihat alamatv()
     double t = 0;
    for (int u = 0; u < ulang; ++u) { g_sidik = u == 0;
        for (R &x : r) { VU1State s = x.st; std::memcpy(m, x.m.data(), 0x4000); kofVuAktif(x.a.data(), unsigned(x.a.size()));
            const auto a = std::chrono::steady_clock::now(); const bool ok = kofVuJalan(s, m, reinterpret_cast<PS2Memory *>(m)); t += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
            if (!u) { static const uint32_t pemisah[4] = {0xFEEDF00D, 0xFEEDF00D, 0xFEEDF00D, 0xFEEDF00D}; if (g_f) std::fwrite(pemisah, 16, 1, g_f); sidik(m, 0x4000); sidik(s.vf, sizeof s.vf); sidik(s.vi, sizeof s.vi); sidik(&ok, 1); sidik(&s.mac, 4); sidik(&s.clip, 4); } } }
    if (std::getenv("ASLI")) laporAsli();
    std::printf("%zu program, paket %llu bait, sidik %016llx, %.3f ms per frame\n", r.size(), (unsigned long long)(g_paket / ulang), (unsigned long long)g_h, t * 1000 / ulang);
#if defined(KOF_VU_CEK)
    std::printf("maks/mini %llu, aneh %llu; akses %llu, lewat ujung %llu\n", (unsigned long long)g_vuCek[0], (unsigned long long)g_vuCek[1], (unsigned long long)g_vuCek[2], (unsigned long long)g_vuCek[3]);
#endif
}
