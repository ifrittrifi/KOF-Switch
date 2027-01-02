#include "perekam.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <zlib.h>
#ifdef KOF_JPEG
#include <jpeglib.h>
#endif

namespace perekam {
namespace {
using Bait = std::vector<uint8_t>;
constexpr uint32_t kBagian = 24u << 20;     // satu zip masih muat dilampirkan
constexpr int kMaksBagian = 6;            // bagian terakhir hanya untuk data kinerja: gambar berhenti lebih dulu
constexpr size_t kBarisLaporan = 600;       // laporan ditulis tiap 10 detik
Atur A;
std::mutex kunci; std::condition_variable ada;
struct Kerja { int jenis; std::string nama; Bait isi; uint64_t vsync; const uint8_t *px; int w, h; std::atomic<int> *pakai; };   // 0 berkas 1 video 2 potret
std::deque<Kerja> antre; std::vector<Frame> baris; std::string nama_[8];
std::atomic<bool> nyala{false}, pelan{false}; bool tutup = false; std::thread utas; uint32_t nLewat = 0;

// ---- zip yang selalu utuh: daftar isinya ditulis ulang di belakang setiap penambahan ----
struct Entri { std::string nama; uint32_t crc, n, asli, awal; uint16_t cara; };
FILE *fz = nullptr; std::vector<Entri> isiZip; uint32_t akhir = 0; int bagian = 0; bool penuh = false;
void u16(Bait &b, uint32_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); }
void u32(Bait &b, uint32_t v) { u16(b, v & 0xFFFF); u16(b, v >> 16); }
void tag(Bait &b, const char *s) { b.insert(b.end(), s, s + 4); }
void masuk(const std::string &nama, const uint8_t *d, size_t n, bool padat)
{
    Entri e{nama, uint32_t(crc32(0, d, uInt(n))), uint32_t(n), uint32_t(n), akhir, 0}; Bait k; const uint8_t *p = d;
    if (padat) {
        z_stream z{}; k.resize(compressBound(uLong(n)) + 64);
        if (deflateInit2(&z, 4, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) == Z_OK) {
            z.next_in = const_cast<Bytef *>(d); z.avail_in = uInt(n); z.next_out = k.data(); z.avail_out = uInt(k.size());
            if (deflate(&z, Z_FINISH) == Z_STREAM_END) { e.cara = 8; e.n = uint32_t(z.total_out); p = k.data(); }
            deflateEnd(&z);
        }
    }
    Bait h; u32(h, 0x04034B50); u16(h, 20); u16(h, 0); u16(h, e.cara); u32(h, 0x5A210000); u32(h, e.crc); u32(h, e.n); u32(h, e.asli); u16(h, uint32_t(nama.size())); u16(h, 0);
    h.insert(h.end(), nama.begin(), nama.end());
    std::fseek(fz, long(akhir), SEEK_SET); std::fwrite(h.data(), 1, h.size(), fz); std::fwrite(p, 1, e.n, fz); akhir += uint32_t(h.size()) + e.n;
    std::erase_if(isiZip, [&](const Entri &x) { return x.nama == nama; });       // nama sama = versi baru menggantikan
    isiZip.push_back(std::move(e)); Bait c;
    for (const Entri &x : isiZip) {
        u32(c, 0x02014B50); u16(c, 20); u16(c, 20); u16(c, 0); u16(c, x.cara); u32(c, 0x5A210000); u32(c, x.crc); u32(c, x.n); u32(c, x.asli);
        u16(c, uint32_t(x.nama.size())); u16(c, 0); u16(c, 0); u16(c, 0); u16(c, 0); u32(c, 0); u32(c, x.awal); c.insert(c.end(), x.nama.begin(), x.nama.end());
    }
    const uint32_t nc = uint32_t(c.size());
    u32(c, 0x06054B50); u16(c, 0); u16(c, 0); u16(c, uint32_t(isiZip.size())); u16(c, uint32_t(isiZip.size())); u32(c, nc); u32(c, akhir); u16(c, 0);
    std::fwrite(c.data(), 1, c.size(), fz); std::fflush(fz);
}
void buka()
{
    char n[300]; std::snprintf(n, sizeof n, "%s-%d.zip", A.awalan.c_str(), ++bagian);
    if (fz) std::fclose(fz);
    fz = std::fopen(n, "wb"); isiZip.clear(); akhir = 0;
    if (!fz) { std::printf("[perekam] %s tidak bisa ditulis\n", n); penuh = true; return; }
    if (A.peta) { static const Bait p = A.peta(); if (!p.empty()) masuk("peta.gz", p.data(), p.size(), false); }
}
// Bagian baru dibuka hanya saat diperlukan; setelah bagian terakhir penuh, perekaman berhenti.
bool tambah(const std::string &nama, const uint8_t *d, size_t n, bool padat)
{
    if (penuh || !fz || !n || (!padat && bagian == kMaksBagian)) return false;
    if (akhir + (padat ? n / 2 : n) > kBagian) {
        if (bagian == kMaksBagian) { penuh = true; return false; }
        buka(); if (!fz) return false;
    }
    masuk(nama, d, n, padat); return true;
}
bool tambah(const std::string &nama, const std::string &s) { return tambah(nama, reinterpret_cast<const uint8_t *>(s.data()), s.size(), true); }

// ---- JPEG ----
void jpeg(const uint8_t *px, int w, int h, int mutu, uint64_t vsync, Bait &o)
{
#ifdef KOF_JPEG
    jpeg_compress_struct c{}; jpeg_error_mgr e; c.err = jpeg_std_error(&e); jpeg_create_compress(&c);
    unsigned char *m = nullptr; unsigned long n = 0; jpeg_mem_dest(&c, &m, &n);
    c.image_width = JDIMENSION(w); c.image_height = JDIMENSION(h); c.input_components = 4; c.in_color_space = JCS_EXT_RGBX;
    jpeg_set_defaults(&c); jpeg_set_quality(&c, mutu, TRUE); c.dct_method = JDCT_IFAST; jpeg_start_compress(&c, TRUE);
    char t[40]; std::snprintf(t, sizeof t, "vsync=%llu", (unsigned long long)vsync); jpeg_write_marker(&c, JPEG_COM, reinterpret_cast<const JOCTET *>(t), unsigned(std::strlen(t)));
    while (c.next_scanline < c.image_height) { JSAMPROW r = const_cast<uint8_t *>(px + size_t(c.next_scanline) * size_t(w) * 4); jpeg_write_scanlines(&c, &r, 1); }
    jpeg_finish_compress(&c); jpeg_destroy_compress(&c); o.assign(m, m + n); std::free(m);
#endif
}
void angka(Bait &b, int w, int x, int y, const char *s, int z)       // 0-9 dan titik, 3x5, kuning di atas hitam
{
    static constexpr uint16_t g[11] = {075557, 026227, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717, 000002};
    for (; *s; ++s, x += 4 * z) {
        const int k = *s == '.' ? 10 : *s - '0';
        for (int j = -1; j < 6 * z; ++j) for (int i = -1; i < 4 * z - 1; ++i) {
            const bool isi = k >= 0 && k <= 10 && i >= 0 && j >= 0 && i < 3 * z && j < 5 * z && (g[k] >> (14 - (j / z * 3 + i / z)) & 1);
            uint8_t *p = &b[(size_t(y + j) * size_t(w) + size_t(x + i)) * 4]; p[0] = p[1] = isi ? 255 : 0; p[2] = 0;
        }
    }
}

// ---- video: MJPEG dalam AVI, potongan pendek supaya yang hilang saat ditutup paksa hanya beberapa detik ----
struct { Bait mov; std::vector<std::pair<uint32_t, uint32_t>> ix; uint32_t w = 0, h = 0; int ke = 0; uint64_t awal = 0, akhir = 0; } vid;
void videoTulis()
{
    if (vid.ix.empty()) return;
    const uint32_t n = uint32_t(vid.ix.size()), nm = uint32_t(vid.mov.size());
    const uint32_t per = n > 1 ? std::max<uint32_t>(1, uint32_t((vid.akhir - vid.awal + (n - 1) / 2) / (n - 1))) : 7;      // vsync per gambar
    Bait a; tag(a, "RIFF"); u32(a, 4 + 8 + 192 + 12 + nm + 8 + n * 16); tag(a, "AVI ");
    tag(a, "LIST"); u32(a, 192); tag(a, "hdrl"); tag(a, "avih"); u32(a, 56);
    for (uint32_t v : {per * 1000000u / 60u, 0u, 0u, 0x10u, n, 0u, 1u, 0u, vid.w, vid.h, 0u, 0u, 0u, 0u}) u32(a, v);
    tag(a, "LIST"); u32(a, 116); tag(a, "strl"); tag(a, "strh"); u32(a, 56); tag(a, "vids"); tag(a, "MJPG");
    for (uint32_t v : {0u, 0u, 0u, per, 60u, 0u, n, 0u, ~0u, 0u}) u32(a, v);
    u16(a, 0); u16(a, 0); u16(a, vid.w); u16(a, vid.h);
    tag(a, "strf"); u32(a, 40); for (uint32_t v : {40u, vid.w, vid.h}) u32(a, v);
    u16(a, 1); u16(a, 24); tag(a, "MJPG"); for (uint32_t v : {vid.w * vid.h * 3, 0u, 0u, 0u, 0u}) u32(a, v);
    tag(a, "LIST"); u32(a, 4 + nm); tag(a, "movi"); a.insert(a.end(), vid.mov.begin(), vid.mov.end());
    tag(a, "idx1"); u32(a, n * 16); for (const auto &x : vid.ix) { tag(a, "00dc"); u32(a, 0x10); u32(a, x.first + 4); u32(a, x.second); }
    char t[48]; std::snprintf(t, sizeof t, "video_%03d.avi", ++vid.ke); tambah(t, a.data(), a.size(), false);
    vid.mov.clear(); vid.ix.clear();
}
void kerjakan(Kerja &k)
{
    if (k.jenis == 0) { tambah(k.nama, k.isi.data(), k.isi.size(), true); return; }
    Bait b; if (!penuh && bagian < kMaksBagian) b.assign(k.px, k.px + size_t(k.w) * size_t(k.h) * 4);    // memori GPU lambat dibaca: salin sekali lalu lepas
    k.pakai->store(0, std::memory_order_release); if (b.empty()) return;
    Bait o; char t[48]; std::snprintf(t, sizeof t, "%llu", (unsigned long long)k.vsync); angka(b, k.w, 6, 6, t, k.jenis == 1 ? 2 : 3);
    jpeg(b.data(), k.w, k.h, k.jenis == 1 ? 50 : 85, k.vsync, o); if (o.empty()) return;
    if (k.jenis == 2) { std::snprintf(t, sizeof t, "potret_%06llu.jpg", (unsigned long long)k.vsync); tambah(t, o.data(), o.size(), false); return; }
    if (!vid.ix.empty() && k.vsync - vid.akhir > 60) videoTulis();               // jeda panjang: mulai berkas baru agar waktunya tetap benar
    if (vid.ix.empty()) vid.awal = k.vsync;
    vid.w = uint32_t(k.w); vid.h = uint32_t(k.h); vid.akhir = k.vsync; const uint32_t n = uint32_t(o.size());
    vid.ix.push_back({uint32_t(vid.mov.size()), n}); tag(vid.mov, "00dc"); u32(vid.mov, n); vid.mov.insert(vid.mov.end(), o.begin(), o.end()); if (n & 1) vid.mov.push_back(0);
    if (vid.ix.size() >= 60) videoTulis();
}

// ---- laporan ----
std::string kejadian; uint64_t nSemua = 0, nTepat = 0, nTiga = 0, nTigaTepat = 0; int lapKe = 0, nKejadian = 0;
void laporan(const std::vector<Frame> &v)
{
    if (v.empty()) return;
    int nu = 0; while (nu < 8 && !nama_[nu].empty()) ++nu;
    char t[512]; std::string s = "vsync,selang_ms";
    for (int i = 0; i < nu; ++i) s += "," + nama_[i];
    s += ",gpu,tunggu_gpu,tunggu_layar,prim,gambar,pass,tekstur_baru,baca_balik,pipa_baru,suara_putus,tombol,tiga\n";
    for (const Frame &f : v) {
        int n = std::snprintf(t, sizeof t, "%llu,%.2f", (unsigned long long)f.vsync, f.selang);
        for (int i = 0; i < nu; ++i) n += std::snprintf(t + n, sizeof t - size_t(n), ",%.2f", f.utas[i]);
        std::snprintf(t + n, sizeof t - size_t(n), ",%.2f,%.2f,%.2f,%u,%u,%u,%u,%u,%u,%u,%x,%d\n", f.gpu, f.tungguGpu, f.tungguLayar, f.prim, f.gambar, f.pass, f.tekstur, f.balik, f.pipa, f.suaraPutus, f.tombol, f.tiga);
        s += t;
        const bool tepat = f.selang < 20.0f; ++nSemua; nTepat += tepat; if (f.tiga) { ++nTiga; nTigaTepat += tepat; }
    }
    std::snprintf(t, sizeof t, "perf_%03d.csv", ++lapKe); tambah(t, s);
    auto catat = [&](const Frame *a, size_t n, const char *apa) {
        if (nKejadian >= 1500) return;
        double sl = 0, u[8]{}, g = 0, tg = 0, tl = 0; uint32_t pu = 0, pi = 0, tx = 0, bb = 0;
        for (size_t i = 0; i < n; ++i) { sl += a[i].selang; for (int k = 0; k < nu; ++k) u[k] += a[i].utas[k]; g += a[i].gpu; tg += a[i].tungguGpu; tl += a[i].tungguLayar; pu += a[i].suaraPutus; pi += a[i].pipa; tx += a[i].tekstur; bb += a[i].balik; }
        int m = 0; for (int k = 1; k < nu; ++k) if (u[k] > u[m]) m = k;
        const bool gpu = g > u[m]; char b[512]; int p = std::snprintf(b, sizeof b, "%s vsync %6llu-%6llu %s %5.1f ms/frame |", apa, (unsigned long long)a[0].vsync, (unsigned long long)a[n - 1].vsync, a[0].tiga ? "3D" : "2D", sl / double(n));
        for (int k = 0; k < nu; ++k) p += std::snprintf(b + p, sizeof b - size_t(p), " %s %.1f", nama_[k].c_str(), u[k] / double(n));
        std::snprintf(b + p, sizeof b - size_t(p), " gpu %.1f tungguGpu %.1f tungguLayar %.1f | pipa %u tekstur %u balik %u suaraPutus %u | terberat: %s\n", g / double(n), tg / double(n), tl / double(n), pi, tx, bb, pu, gpu ? "gpu" : nama_[m].c_str());
        kejadian += b; ++nKejadian;
    };
    for (size_t i = 0; i + 30 <= v.size(); i += 60) {
        const size_t n = std::min<size_t>(60, v.size() - i); double sl = 0; for (size_t k = 0; k < n; ++k) sl += v[i + k].selang;
        if (sl / double(n) > 17.1) catat(&v[i], n, "lambat");
        else for (size_t k = 0; k < n; ++k) if (v[i + k].selang > 25.0f) catat(&v[i + k], 1, "sentak");
    }
    std::snprintf(t, sizeof t, "%s\nFrame tepat waktu (<20 ms): %.1f%% dari %llu; adegan 3D: %.1f%% dari %llu\nGambar yang dilewati perekam: %u\n\n", A.versi.c_str(),
                  100.0 * double(nTepat) / double(std::max<uint64_t>(nSemua, 1)), (unsigned long long)nSemua, 100.0 * double(nTigaTepat) / double(std::max<uint64_t>(nTiga, 1)), (unsigned long long)nTiga, nLewat);
    tambah("laporan.txt", t + kejadian);
    if (!A.log.empty()) if (std::fflush(stdout); FILE *f = std::fopen(A.log.c_str(), "rb")) {
        Bait b; uint8_t d[4096]; size_t n; while ((n = std::fread(d, 1, sizeof d, f)) && b.size() < (4u << 20)) b.insert(b.end(), d, d + n);
        std::fclose(f); tambah("log.txt", b.data(), b.size(), true);
    }
}
void utama()
{
    if (A.utas) A.utas("perekam");
    buka(); baris.reserve(kBarisLaporan * 2);
    std::unique_lock<std::mutex> l(kunci);
    for (;;) {
        ada.wait(l, [] { return tutup || !antre.empty() || baris.size() >= kBarisLaporan; });
        if (!antre.empty()) { Kerja k = std::move(antre.front()); antre.pop_front(); l.unlock(); kerjakan(k); l.lock(); continue; }
        if (!baris.empty()) { std::vector<Frame> v; v.reserve(kBarisLaporan * 2); v.swap(baris); l.unlock(); if (tutup) videoTulis(); laporan(v); l.lock(); continue; }
        if (tutup) break;
    }
    l.unlock(); videoTulis(); if (fz) std::fclose(fz);
    fz = nullptr;
}
}

void mulai(const Atur &a)
{
    if (nyala || utas.joinable()) return;
    A = a;
    for (int i = 1; i <= kMaksBagian; ++i) std::remove((A.awalan + "-" + std::to_string(i) + ".zip").c_str());      // sisa permainan sebelumnya
    nyala = true; utas = std::thread(utama);
}
bool jalan() { return nyala.load(std::memory_order_relaxed); }
bool lambat() { return pelan.load(std::memory_order_relaxed); }
void namaUtas(int ke, const char *n) { if (ke >= 0 && ke < 8) { std::lock_guard<std::mutex> l(kunci); nama_[ke] = n; } }
void frame(const Frame &f)
{
    if (!jalan()) return;
    static float r[20]; static int i = 0; static float jum = 0; const float s = std::min(f.selang, 60.0f);
    jum += s - r[i]; r[i] = s; i = (i + 1) % 20; pelan.store(jum > 20 * 17.9f, std::memory_order_relaxed);
    std::lock_guard<std::mutex> l(kunci); baris.push_back(f); if (baris.size() == kBarisLaporan) ada.notify_one();
}
Minta minta(uint64_t vsync, bool tiga)
{
    if (!jalan() || !A.layar) return Tidak;
    // Selang ganjil: kedip yang muncul selang satu frame tetap tertangkap.
    static uint64_t v = 0, p = 300;
    if (tiga && vsync >= p) { p = vsync + 601; return Potret; }
    if (vsync < v) return Tidak;
    v = vsync + (tiga ? 7 : 31); return Video;
}
void gambar(Minta jenis, uint64_t vsync, const uint8_t *px, int w, int h, std::atomic<int> *pakai)
{
    std::lock_guard<std::mutex> l(kunci);
    if (!jalan()) { pakai->store(0); return; }
    antre.push_back({jenis == Potret ? 2 : 1, {}, {}, vsync, px, w, h, pakai}); ada.notify_one();
}
void serah(const std::string &n, Bait &&d)
{
    if (!jalan()) return;
    std::lock_guard<std::mutex> l(kunci); antre.push_back({0, n, std::move(d), 0, nullptr, 0, 0, nullptr}); ada.notify_one();
}
void dilewati() { ++nLewat; }
void selesai()
{
    if (!nyala.exchange(false)) return;
    { std::lock_guard<std::mutex> l(kunci); tutup = true; ada.notify_one(); }
    utas.join();
}
}
