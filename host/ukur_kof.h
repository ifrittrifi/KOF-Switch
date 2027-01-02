// Menghubungkan perender (GsvkUkur) dan hitungan runtime ke alat ukur (perekam.h). Sama untuk Switch dan simulasi.
#pragma once
#include "gsvk.h"
#include "kof_asli.h"
#include "perekam.h"
#include <algorithm>
#include <chrono>
uint64_t spu2AudioUnderruns();
struct UkurKof final : GsvkUkur {
    void (*utas)(double *ms8) = nullptr;            // jumlah waktu CPU tiap thread sejak awal (milidetik)
    double (*detikGpu)() = nullptr;
    unsigned (*tombol)() = nullptr;
    void frame(uint64_t vsync, const GsvkHitung &h) override
    {
        if (!perekam::jalan()) return;
        const auto kini = std::chrono::steady_clock::now(); double u[8]{}; if (utas) utas(u);
        const double g = detikGpu ? detikGpu() : 0; const uint64_t titik = g_asli.titik, pu = spu2AudioUnderruns();
        perekam::Frame f{}; f.vsync = vsync; f.selang = std::chrono::duration<float, std::milli>(kini - m_t).count();
        for (int i = 0; i < 8; ++i) f.utas[i] = float(std::max(0.0, u[i] - m_u[i]));
        f.gpu = float((g - m_g) * 1e3); f.tungguGpu = float((h.detikTunggu - m_h.detikTunggu) * 1e3); f.tungguLayar = float((h.detikLayar - m_h.detikLayar) * 1e3);
        f.prim = uint32_t(h.prim - m_h.prim); f.gambar = uint32_t(h.gambar - m_h.gambar); f.pass = uint32_t(h.pass - m_h.pass); f.tekstur = uint32_t(h.unggahTekstur - m_h.unggahTekstur);
        f.balik = uint32_t(h.bacaBalik - m_h.bacaBalik); f.pipa = uint32_t(h.pipa - m_h.pipa); f.suaraPutus = uint32_t(pu - m_pu); f.tombol = tombol ? tombol() : 0;
        m_diam = titik != m_titik ? 0 : std::min(m_diam + 1, 99); m_tiga = f.tiga = m_diam < 30;
        if (m_ada) perekam::frame(f);               // frame pertama belum punya pembanding
        m_ada = true; m_t = kini; m_g = g; m_h = h; m_titik = titik; m_pu = pu; std::copy_n(u, 8, m_u);
    }
    int minta(uint64_t vsync, int &w, int &h) override
    {
        const auto m = perekam::minta(vsync, m_tiga); w = m == perekam::Potret ? 1280 : 640; h = m == perekam::Potret ? 720 : 360; return m;
    }
    void gambar(int jenis, uint64_t vsync, const uint8_t *p, int w, int h, std::atomic<int> *pakai) override { perekam::gambar(perekam::Minta(jenis), vsync, p, w, h, pakai); }
    void dilewati() override { perekam::dilewati(); }
private:
    int m_diam = 99; bool m_ada = false, m_tiga = false; std::chrono::steady_clock::time_point m_t{}; double m_u[8]{}, m_g = 0; GsvkHitung m_h{}; uint64_t m_titik = 0, m_pu = 0;
};
