#include "profil_kof.h"
#include <atomic>
#include <cstdlib>
extern std::atomic<uint64_t> g_kofLebarVsync;      // vsync terakhir kamera 3D dilebarkan (runtime/kof_tamu.cpp)
namespace {
struct Profil final : GsvkProfil {
    const char *nama() const override { return "KOF 2006"; }
    bool lebar(uint64_t v) override { const uint64_t l = g_kofLebarVsync.load(std::memory_order_relaxed); return l && v < l + 4; }
};
}
GsvkProfil *kofProfil()
{
    static Profil p; const char *e = std::getenv("KOF_PROFIL_GS");
    return e && e[0] == '0' ? nullptr : &p;
}
