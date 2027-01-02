#include "ukur_kof.h"
// Simulasi jalur deko3d: gsvk -> gsdk.cpp (sama dengan Switch) -> dk_tiruan.cpp -> SwiftShader.
//   KOF_POTRET=dir:detik  KOF_LAYAR=1280x960  KOF_FPS=1 (gambar penghitung)
#include "gsdk.h"
#include "profil_kof.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
extern std::unique_ptr<GSRasterBackend> (*g_buatPerender)();
extern void (*g_utasMulai)(const char *);
extern void (*g_dkTampil)(const uint8_t *, uint32_t, uint32_t);
bool kofLewatiPada(uint64_t vsync);
namespace {
std::string dir; double tiap = 0, nanti = 0, kini = 0;
struct LayarSim final : GsvkLayar {
    GsvkLayar *l = nullptr;
    bool mulai(VkCommandBuffer &c, VkImage &g, VkExtent2D &e, uint64_t v) override
    {
        kini = v / 60.0; if (tiap <= 0 || kini < nanti) return false;
        while (nanti <= kini) nanti += tiap;
        return l->mulai(c, g, e, v);
    }
    void selesai() override { l->selesai(); }
} g_l;
void simpan(const uint8_t *p, uint32_t w, uint32_t h)
{
    char n[512]; std::snprintf(n, sizeof n, "%s/%07.2f.ppm", dir.c_str(), kini); FILE *f = std::fopen(n, "wb"); if (!f) return;
    std::vector<uint8_t> o(size_t(w) * h * 3); for (size_t i = 0; i < size_t(w) * h; ++i) for (int k = 0; k < 3; ++k) o[i * 3 + k] = p[i * 4 + k];
    std::fprintf(f, "P6\n%u %u\n255\n", w, h); std::fwrite(o.data(), 1, o.size(), f); std::fclose(f);
}
std::unique_ptr<GSRasterBackend> buat()
{
    if (const char *e = std::getenv("KOF_POTRET")) { const std::string s = e; const size_t c = s.rfind(':'); dir = s.substr(0, c); tiap = c == std::string::npos ? 5 : std::atof(s.c_str() + c + 1); }
    static uint64_t jendela[512]; GsdkAtur k; k.jendela = jendela; k.fps = std::getenv("KOF_FPS") != nullptr; k.ukuran = [](uint32_t &w, uint32_t &h) { w = 1280; h = 960; if (const char *e = std::getenv("KOF_LAYAR")) std::sscanf(e, "%ux%u", &w, &h); };
    k.log = [](const char *t) { std::fprintf(stderr, "%s\n", t); }; g_dkTampil = simpan; GsvkAlat a; if (!gsdk_mulai(k, a, g_l.l)) return nullptr;
    GsvkAturan r; r.layar = &g_l; r.profil = kofProfil(); r.lewati = kofLewatiPada; r.jalurKlip = [](bool b) { static const bool tanpa = std::getenv("KOF_TANPAKLIP") != nullptr; g_asliBoleh.store(b && !tanpa, std::memory_order_relaxed); }; r.utas = [](const char *n) { if (g_utasMulai) g_utasMulai(n); }; r.folder = std::getenv("KOF_CACHE"); if (const char *e = std::getenv("KOF_REKAM")) { static UkurKof u; u.detikGpu = gsdk_detikGpu; perekam::Atur k; k.awalan = e; k.versi = "KOF-Switch simulasi deko3d"; perekam::mulai(k); r.ukur = &u; }
    return gsvk_buat(a, r);
}
}
bool g_simDeko = (g_buatPerender = buat, true);
