#include "profil_kof.h"
#include <atomic>
#include <cstdlib>
extern std::atomic<uint64_t> g_kofLebarVsync;      // vsync terakhir kamera pertandingan dilebarkan, 0 = tidak bertanding (runtime/kof_tamu.cpp)
namespace {
struct Profil final : GsvkProfil {
    const char *nama() const override { return "KOF 2006"; }
    // Lebar selama kamera pertandingan baru saja diatur, atau HUD masih tergambar (kilatan super dan jeda membekukan kamera).
    // Menu sesudah tanding tidak punya keduanya, walau arena masih digambar game di balik latarnya.
    int m_tanpaHud = 100;
    bool lebar(uint64_t v) override
    {
        const uint64_t l = g_kofLebarVsync.load(std::memory_order_relaxed); if (m_tanpaHud < 100) ++m_tanpaHud;
        return l && (v < l + 6 || m_tanpaHud < 4);
    }
    // HUD pertarungan. Atas (y 0-64): potret, nama, darah, waktu, pertahanan. Bawah: meteran tenaga. Samping: hitungan combo.
    std::pair<float, float> sabuk() override { return {128.f, 192.f}; }             // batang darah polos di antara potret dan rumah meteran pertahanan
    Letak letak2d(float x0, float y0, float x1, float y1) override
    {
        if (x1 - x0 >= 636) return Letak::Utuh;
        const float yc = (y0 + y1) * .5f, h = y1 - y0; const Letak sisi = x0 + x1 < 640 ? Letak::Kiri : Letak::Kanan;
        if (y0 > -1 && y1 < 65) return h > 15 && h < 17 && y0 > 4 && y0 < 6 ? sisi : Letak::Regang;                  // tulisan nama tidak ikut sabuk
        if (y0 > 36 && y0 < 40 && h > 31 && h < 33 && (x1 < 106 || x0 > 534)) return sisi;                           // koin ronde; tidak boleh menimpa tulisan WINS di sebelahnya
        if (yc > 423 && yc < 426 && x0 < 1 && x1 > 90 && x1 < 100) m_tanpaHud = 0;                                   // ujung kiri bingkai meteran tenaga
        if (yc > 423 && yc < 426) return sisi;                                                                       // bingkai, angka, kilau tenaga
        if (y0 > 421 && y1 < 439) return sisi;                                                                       // isi meteran tenaga
        if (y0 > 40 && yc < 165 && h < 130 && (x1 <= 300 || x0 >= 340)) return sisi;                               // angka HITS, juga saat membesar
        if (y0 > 95 && y1 < 190 && h < 34 && (x1 <= 240 || x0 >= 400)) return sisi;                                 // HITS, FIRST ATTACK
        return Letak::Tengah;
    }
};
}
GsvkProfil *kofProfil()
{
    static Profil p; const char *e = std::getenv("KOF_PROFIL_GS");
    return e && e[0] == '0' ? nullptr : &p;
}
