#include "profil_kof.h"
#include <atomic>
#include <cmath>
#include <cstdlib>
extern std::atomic<uint64_t> g_kofLebarVsync;      // vsync terakhir kamera pertandingan dilebarkan, 0 = tidak bertanding (runtime/kof_tamu.cpp)
extern std::atomic<bool> g_kofLayarLebar, g_kofAdegan;          // config: widescreen; adegan 3D tanpa petarung
namespace {
using P = GsvkProfil::Potong;
// Skala mendatar 0,75 = bentuk benar di 16:9. Tepi layar 0 dan 640; isi 4:3 menempati 80..560.
constexpr float L = 4096;
constexpr P KIRI[] = {{-L, L, -.75f * L, .75f * L}}, KANAN[] = {{-L, L, 160 - .75f * L, 160 + .75f * L}}, TENGAH[] = {{-L, L, 80 - .75f * L, 80 + .75f * L}};
// Batang atas pertarungan: ujung menempel ke tepi, tengah tetap, bagian polos 128..192 (dan cerminannya) memanjang.
constexpr P SABUK[] = {{-L, 128, -.75f * L, 96}, {128, 192, 96, 224}, {192, 448, 224, 416}, {448, 512, 416, 544}, {512, L, 544, 160 + .75f * L}};
// Menu. Yang tidak menyentuh tepi dipotong di 0..640 seperti di layar aslinya: tombol diparkir game tepat di luar tepi.
constexpr P MENU[] = {{0, 640, 80, 560}};
constexpr P CERMIN[] = {{0, 640, 80, 560}, {0, 320.f / 3, 80, 0}, {640 - 320.f / 3, 640, 640, 560}};                       // latar disambung cerminannya
constexpr P TARIK[] = {{0, 640, 80, 560}, {0, 2, 80, 0}, {638, 640, 640, 560}};                                             // garis rel lurus diteruskan
constexpr float W = 32, w = W * .75f;                                                                                       // kepala menu: hanya 32 satuan terluar yang rata
constexpr float S = 80 - 3 * w, U = S / .75f;                                                                               // bolak-balik empat kali sampai tepi
constexpr P REL[] = {{0, 640, 80, 560}, {0, W, 80, 80 - w}, {0, W, 80 - 2 * w, 80 - w}, {0, W, 80 - 2 * w, S}, {W - U, W, 0, S},
                     {640 - W, 640, 560 + w, 560}, {640 - W, 640, 560 + w, 560 + 2 * w}, {640 - W, 640, 640 - S, 560 + 2 * w}, {640 - W, 640 - W + U, 640 - S, 640}};
constexpr P MUAT_KIRI[] = {{0, 636, 0, 477}, {634, 636, 477, 640}}, MUAT_KANAN[] = {{4, 640, 163, 640}, {4, 6, 163, 0}};       // layar muat: gambar di satu sisi, sisanya hitam
template <int N> const P *beri(const P (&p)[N], int &n) { n = N; return p; }

struct Profil final : GsvkProfil {
    const char *nama() const override { return "KOF 2006"; }
    // Bertanding: kamera pertandingan baru saja diatur, atau HUD masih tergambar (kilatan super dan jeda membekukan kamera).
    // Demo tidak punya HUD: sekali bertanding tetap bertanding sampai latar menu muncul atau petarung hilang.
    int m_tanpaHud = 100, m_tanpaMuat = 100, m_tanpaLatar = 100; enum { HUD, JENDELA, LATAR } m_lapis = HUD; bool m_logo = true, m_muatKanan = false; bool m_tanding = false, m_adegan = false;
    bool lebar(uint64_t v) override
    {
        const uint64_t l = g_kofLebarVsync.load(std::memory_order_relaxed); if (m_tanpaHud < 100) ++m_tanpaHud; if (m_tanpaMuat < 100) ++m_tanpaMuat; if (m_tanpaLatar < 100) ++m_tanpaLatar;
        m_tanding = l && (v < l + 6 || m_tanpaHud < 4 || (m_tanding && m_tanpaLatar > 2 && m_tanpaMuat > 2));
        m_adegan = !m_tanding && g_kofAdegan.load(std::memory_order_relaxed) && m_tanpaLatar > 2 && m_tanpaMuat > 2;
        return g_kofLayarLebar.load(std::memory_order_relaxed);
    }
    bool tigaDimensiUtuh() const override { return m_tanding; }
    const P *susun(const Bidang &b, int &n) override { return m_tanding ? tanding(b, n) : m_adegan ? adegan(b, n) : menu(b, n); }
    // Pembuka Story: latar 3D selebar layar, teks di tengah.
    const P *adegan(const Bidang &b, int &n)
    {
        if (latar(b)) { m_tanpaLatar = 0; m_adegan = false; return menu(b, n); }
        n = 0; if (!b.depan || b.x1 - b.x0 >= 636) return b.x1 - b.x0 >= 636 && b.tekstur && !b.dariLayar && b.depan ? menu(b, n) : nullptr;
        const P *p = menu(b, n); return m_tanpaMuat == 0 ? p : (n = 1, TENGAH);
    }

    static bool latar(const Bidang &b) { const float l = b.x1 - b.x0, h = b.y1 - b.y0; return (b.x0 > -1 || b.x1 < 641) && (b.x0 < 1 || b.x1 > 639) && h > 254 && h < 257 && l > 254 && l < 257; }     // ubin latar menu
    // Jendela (menu jeda, menu sesudah tanding): dua panel biru yang melewati tepi, simetris terhadap y 224, dengan rel 32 satuan di tepi atas dan bawahnya.
    float m_jy0 = -1, m_jy1 = -1;
    static bool panel(const Bidang &b)
    {
        const auto di = [&](float y) { return b.y0 > y - 1 && b.y0 < y + 1; };
        return (b.x0 < -50 || b.x1 > 690) && b.x1 - b.x0 > 500 && (di(32) || di(64)) && b.y0 + b.y1 > 446 && b.y0 + b.y1 < 450;
    }
    const P *jendela(const Bidang &b, int &n)                                                                           // n = 0: bukan bagian bingkai jendela
    {
        n = 0; const float h = b.y1 - b.y0;
        if (panel(b)) { m_jy0 = b.y0; m_jy1 = b.y1; n = 1; return TENGAH; }
        return m_jy0 > 0 && (b.x0 < 1 || b.x1 > 639) && h > 30 && h < 34 && (std::fabs(b.y0 - m_jy0) < 1 || std::fabs(b.y1 - m_jy1) < 1) ? beri(TARIK, n) : nullptr;
    }
    // HUD pertarungan. Atas (y 0-64): potret, nama, darah, waktu, pertahanan. Bawah: meteran tenaga. Samping: hitungan combo.
    const P *tanding(const Bidang &b, int &n)
    {
        const float x0 = b.x0, y0 = b.y0, x1 = b.x1, y1 = b.y1; n = 0;
        if (!b.depan) return nullptr;                                                                                   // kamera sudah dilebarkan
        // Urutan gambar game: HUD dulu, lalu menu jeda atau latar menu sesudah tanding menutupinya.
        if (y0 < 1 && y1 > 47 && y1 < 49 && x1 - x0 >= 636) { m_lapis = HUD; m_jy0 = -1; } else if (latar(b)) { m_lapis = LATAR; m_tanpaLatar = 0; } else if (m_lapis == HUD && panel(b)) m_lapis = JENDELA;
        if (m_lapis == LATAR) return menu(b, n);
        if (m_lapis == JENDELA) { const P *p = jendela(b, n); return p ? p : x1 - x0 >= 636 ? (b.tekstur && y1 - y0 < 440 ? beri(TARIK, n) : nullptr) : beri(MENU, n); }
        if (x1 - x0 >= 636) return nullptr;                                                                             // efek layar penuh
        const float yc = (y0 + y1) * .5f, h = y1 - y0; n = 1; const P *sisi = x0 + x1 < 640 ? KIRI : KANAN;
        if (y0 > -1 && y1 < 65) return h > 15 && h < 17 && y0 > 4 && y0 < 6 ? sisi : beri(SABUK, n);                    // tulisan nama tidak ikut sabuk
        if (y0 > 36 && y0 < 40 && h > 31 && h < 33 && (x1 < 106 || x0 > 534)) return sisi;                              // koin ronde; tidak boleh menimpa tulisan WINS di sebelahnya
        if (yc > 423 && yc < 426 && x0 < 1 && x1 > 90 && x1 < 100) m_tanpaHud = 0;                                      // ujung kiri bingkai meteran tenaga
        if (yc > 423 && yc < 426) return sisi;                                                                          // bingkai, angka, kilau tenaga
        if (y0 > 421 && y1 < 439) return sisi;                                                                          // isi meteran tenaga
        if (y0 > 40 && yc < 165 && h < 130 && (x1 <= 300 || x0 >= 340)) return sisi;                                    // angka HITS, juga saat membesar
        if (y0 > 95 && y1 < 190 && h < 34 && (x1 <= 240 || x0 >= 400)) return sisi;                                     // HITS, FIRST ATTACK
        return TENGAH;
    }
    // Menu, logo, layar muat: tidak ada yang diregangkan. Isi di tengah, latar disambung sampai tepi.
    const P *menu(const Bidang &b, int &n)
    {
        n = 0; if (b.sprite && !b.tekstur) return nullptr;                                                              // penghapusan layar
        if (!b.depan) { if (b.dariLayar) return nullptr; if (b.z < 600) return beri(CERMIN, n); n = 1; return TENGAH; }   // api latar (bidang terjauh); model 3D
        const float x0 = b.x0, y0 = b.y0, x1 = b.x1, y1 = b.y1, l = x1 - x0, h = y1 - y0; const bool tepi = x0 < 1 || x1 > 639;
        if (l >= 636 && h >= 440) { if (!b.tekstur || b.dariLayar) return nullptr; return m_tanpaMuat < 3 ? m_muatKanan ? beri(MUAT_KANAN, n) : beri(MUAT_KIRI, n) : m_logo ? beri(TARIK, n) : beri(CERMIN, n); }
        if (l > 14 && l < 18 && h > 195 && h < 260 && ((x0 > 210 && x0 < 238) || (x0 > 386 && x0 < 414))) { m_tanpaMuat = 0; m_logo = false; m_muatKanan = x0 > 320; }                           // tulisan berjalan NOW LOADING
        if (m_tanpaMuat < 3) { n = 1; return m_muatKanan ? KANAN : KIRI; }
        if (latar(b)) { m_jy0 = -1; m_tanpaLatar = 0; return beri(CERMIN, n); }
        if (const P *p = jendela(b, n)) return p;
        if (tepi && y0 > -1 && y1 < 97 && h > 30 && l < 260) return beri(REL, n);                                       // sarang lebah dan rel atas
        if (tepi && y0 > 415 && y1 < 449 && h > 30) return beri(CERMIN, n);                                             // sarang lebah bawah
        if (tepi && y0 > 366 && y1 < 417 && h > 46) return beri(TARIK, n);                                              // rel bawah
        if (l >= 636) return beri(TARIK, n);                                                                            // pita keterangan
        return beri(MENU, n);
    }
};
}
GsvkProfil *kofProfil()
{
    static Profil p; const char *e = std::getenv("KOF_PROFIL_GS");
    return e && e[0] == '0' ? nullptr : &p;
}
