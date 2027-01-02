// Inti gsvk: perintah GS dari thread game masuk antrean, thread GS menerjemahkannya ke Vulkan.
// VRAM asli tetap dipegang CPU (unggahan, CLUT, transfer); target gambar dipegang GPU pada `skala` kali resolusi.
// Alfa target disimpan sebagai min(As/128, 1): faktor blending PS2 langsung menjadi faktor GPU tanpa dual-source.
#if defined(USE_SSE2NEON)
#include "sse2neon.h"
#else
#include <smmintrin.h>
#endif
#include "alat.h"
#include "vram.h"
#include "shader_spv.h"
#include "runtime/gs/gs_cpu_backend.h"
#include <algorithm>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace gsvk {
namespace {
struct Kotak { int x0, y0, x1, y1; bool kosong() const { return x1 < x0 || y1 < y0; }
    void gabung(const Kotak &k) { x0 = std::min(x0, k.x0); y0 = std::min(y0, k.y0); x1 = std::max(x1, k.x1); y1 = std::max(y1, k.y1); } };
constexpr Kotak KOSONG{1 << 20, 1 << 20, -1, -1};

struct Titik { float x, y, z, s, t, q; uint32_t warna, lain; };                    // 32 byte
struct TitikSprite : Titik { float k[4]; };                                          // + klem = 48 byte
struct Dorong { float layar[4], uv[4], wil[4], kabut[4], uji[4]; };

struct Target {
    bool z; uint32_t fbp, fbw, psm; int w, h; Gambar g, bantu, salin;
    int lukis = 0;                                                                      // baris terbawah yang pernah ditulis GPU + 1
    uint64_t versi = 1, versiSalin = 0; std::vector<uint32_t> gen; std::vector<Kotak> tunda;
};
struct Tekstur { Gambar g; uint8_t amin, amax; uint64_t pakai, isi; };

// Kunci pipeline; tiap medan menjadi konstanta spesialisasi atau keadaan tetap.
struct Pipa {
    uint8_t tme, tfx, tcc, fge, ate, kali, lilitU, lilitV, spr, rt, ffix, fba, date;
    uint8_t blend, op, sf, df, mask, ztst, ztulis, adaZ, isi[3];
    bool operator<(const Pipa &o) const { return std::memcmp(this, &o, sizeof o) < 0; }
};
static_assert(sizeof(Pipa) == 24);
struct Kerja {                                       // semua yang menentukan satu kumpulan gambar
    Pipa p; Dorong d; Target *c, *z; VkImageView tex, date; uint64_t nTex, nDate; uint32_t sampler; VkRect2D sc; float fix;
    uint8_t atst, aref, afail, zmau, amin, amax, adaA, isi;
};

enum Jenis : uint32_t { J_KEADAAN, J_PRIM, J_CLUT, J_TRX, J_DATA, J_TAMPIL, J_HAPUS, J_TULIS, J_BALIK, J_LOMPAT, J_ISI, J_SAMBUNG, J_PAKET, J_RUJUK };
struct Kepala { uint32_t jenis, n; };

class Perender final : public GSRasterBackend {
public:
    Perender(const GsvkAlat &a, const GsvkAturan &r) : m_r(r), S(r.skala) { alatSiap(a, r.log); tabelSiap(); m_cpu.SetRasterThreads(1); siapAwal(); m_ring.resize(RING); m_utas = std::thread([this] { if (m_r.utas) m_r.utas("gs"); lari(); }); }
    ~Perender() override { tuntas(); m_henti = true; bangun(); m_utas.join(); vkDeviceWaitIdle_(A.alat); simpanPipa(); laporan(); }
    static void laporan() { const double n = std::max<double>(H.frame, 1); catat("[gsvk] %llu frame; rata per frame: prim %.0f gambar %.0f pass %.1f tekstur baru %.1f baca balik %.2f; pipeline %llu; thread GS %.2f ms (tunggu GPU %.2f ms)", (unsigned long long)H.frame, H.prim / n, H.gambar / n, H.pass / n, H.unggahTekstur / n, H.bacaBalik / n, (unsigned long long)H.pipa, H.detikGs * 1000 / n, H.detikTunggu * 1000 / n); }

    // ---- sisi thread game ----
    void Initialize(uint8_t *v, uint32_t n) override { tuntas(); m_cpu.Initialize(v, n); m_vram = v; }
    void Reset() override { tuntas(); m_cpu.Reset(); }
    bool Hemat() const override { return true; }
    void Keadaan(const GSDrawState &s) override { if (m_langsung) { m_st = s; m_siapkan = true; return; } if (m_uji) m_ujiSt = s; std::memcpy(pesan(J_KEADAAN, sizeof s), &s, sizeof s); terbit(); }
    void Prim(const GSVertex *v, int n, GSPrimType t, bool sambung) override
    {
        if (m_langsung) { if (!m_lewatGs) prim(v, n, t, sambung); return; }
        if (m_uji) { GSPrimitiveBatch b; b.state = m_ujiSt; b.vertexCount = uint8_t(n); for (int i = 0; i < n; ++i) b.vertices[i] = v[i]; m_uji->Submit(b); }
        if (m_lewatKini) { m_adaStrip = false; return; }
        // Segitiga strip lanjutan: dua titik pertamanya sudah dimiliki thread GS, kirim titik baru saja (56 byte, bukan 160).
        if (sambung && m_adaStrip) { std::memcpy(pesan(J_SAMBUNG, sizeof(GSVertex)), v + 2, sizeof(GSVertex)); terbit(); return; }
        m_adaStrip = t == GS_PRIM_TRISTRIP && n == 3;
        uint8_t *p = pesan(J_PRIM, 8 + n * sizeof(GSVertex)); p[0] = uint8_t(n); p[1] = uint8_t(t); p[2] = sambung;
        std::memcpy(p + 8, v, n * sizeof(GSVertex)); terbit();
    }
    bool BisaStrip() const override { return m_langsung; }
    void SegitigaKlip(const uint8_t *d, uint32_t n, uint32_t ni) override { if (m_langsung && !m_lewatGs) klip(d, n, ni); }
    bool Strip(const GSStripMentah &r) override { return m_langsung && (m_lewatGs || strip(r)); }
    void Submit(const GSPrimitiveBatch &b) override { Keadaan(b.state); Prim(b.vertices.data(), b.vertexCount, b.state.prim.type, false); }
    void LoadClut(const GSTex0Reg &t, const GSTexClutReg &c) override
    { if (m_langsung) { muatClut(t, c); return; } if (m_uji) m_uji->LoadClut(t, c); uint8_t *p = pesan(J_CLUT, sizeof t + sizeof c); std::memcpy(p, &t, sizeof t); std::memcpy(p + sizeof t, &c, sizeof c); terbit(); }
    void BeginTransfer(const GSTransferCommand &c) override { if (m_langsung) { unggahSelesai(); m_trx = c; transfer(); return; } if (m_uji) m_uji->BeginTransfer(c); std::memcpy(pesan(J_TRX, sizeof c), &c, sizeof c); terbit(); }
    // Jalur utama: paket GIF mentah masuk antrean, diterjemahkan dan digambar di thread GS tanpa pesan per primitif.
    bool PaketTunda(const uint8_t *d, uint32_t n, void (*olah)(void *, const uint8_t *, uint32_t), void *siapa) override
    {
        if (m_ujiAda || n > RING / 4) return false;
        const Paket k{olah, siapa, n}; uint8_t *p = pesan(J_PAKET, sizeof k + n); std::memcpy(p, &k, sizeof k); std::memcpy(p + sizeof k, d, n); terbit(); return true;
    }
    // Isi yang tetap di RAM game: cukup penunjuknya yang dikirim. Sidik dihitung di thread GS, yang paling longgar.
    void GambarTunda(const uint8_t *d, uint32_t n, bool tetap) override
    {
        if (!tetap || m_ujiAda || n < 1024 || n > (4u << 20)) { antreGambar(d, n); return; }
        Rujuk r{d, n, 0};
#ifdef GSVK_UJI_LAMBAT
        static const bool cek = std::getenv("GSVK_CEKRUJUK") != nullptr; if (cek) r.cek = sidikCepat(d, n) | 1;
#endif
        std::memcpy(pesan(J_RUJUK, sizeof r), &r, sizeof r); ++m_rujukKirim; terbit();
    }
    uint64_t IsiKirim() const override { const_cast<Perender *>(this)->sebar(); return m_rujukKirim; }
    void IsiTunggu(uint64_t n) override
    {
        if (m_rujukSelesai.load(std::memory_order_acquire) >= n) return;
        std::unique_lock<std::mutex> l(m_kunci); m_rujukDitunggu.store(n, std::memory_order_seq_cst); m_cv.notify_one();
        while (m_rujukSelesai.load(std::memory_order_seq_cst) < n) m_cvHabis.wait_for(l, std::chrono::milliseconds(1));
        m_rujukDitunggu.store(~0ull, std::memory_order_relaxed);
    }
    void Tuntaskan() override { tuntas(); }
    void UploadImage(const uint8_t *d, uint32_t n) override
    {
        if (!m_langsung) { antreGambar(d, n); return; }
        if (!d || !n) return;
        if (n >= 1024 && n <= (4u << 20)) { Isi *i = simpanIsi(d, n); isiMasuk(i); i->pakai.fetch_sub(1, std::memory_order_release); } else data(d, n);
    }
    void antreGambar(const uint8_t *d, uint32_t n)
    {
        if (m_uji) m_uji->UploadImage(d, n);
        if (!d || !n) return;
        if (n >= 1024 && n <= (4u << 20)) {                                            // data besar: kenali dari sidik, simpan sekali
            Isi *i = simpanIsi(d, n); std::memcpy(pesan(J_ISI, sizeof i), &i, sizeof i); terbit(); return;
        }
        while (n) { const uint32_t k = std::min(n, 1u << 20); uint8_t *p = pesan(J_DATA, 4 + k); std::memcpy(p, &k, 4); std::memcpy(p + 4, d, k); terbit(); d += k; n -= k; }
    }
    void Flush() override {}
    void TextureFlush() override {}
    void Sync(GSSyncReason) override {}
    void Tampil(const GSPresentationRequest &q) override { uji(q); uint8_t *p = pesan(J_TAMPIL, sizeof q + 2); std::memcpy(p, &q, sizeof q); p[sizeof q] = m_lewatKini; if (m_r.lewati) m_lewatKini = m_r.lewati(q.vsyncTick); p[sizeof q + 1] = m_lewatKini; sebar();
        // Thread game paling jauh satu frame di depan gambar: latensi tombol tetap kecil dan antrean tidak menumpuk.
        ++m_dikirim; if (m_dikirim - m_tampil.load(std::memory_order_acquire) <= 1) return;
        std::unique_lock<std::mutex> l(m_kunci); m_cv.notify_one(); while (m_dikirim - m_tampil.load(std::memory_order_acquire) > 1) m_cvHabis.wait_for(l, std::chrono::milliseconds(1)); }
    PresentationFrame Present(const GSPresentationRequest &) override { return {}; }
    bool ClearFramebuffer(const GSContext &c, uint32_t rgba) override
    { uint8_t *p = pesan(J_HAPUS, sizeof c + 4); std::memcpy(p, &c, sizeof c); std::memcpy(p + sizeof c, &rgba, 4); terbit(); return true; }
    uint32_t ConsumeLocalToHostBytes(uint8_t *d, uint32_t n) override { tuntas(); return m_cpu.ConsumeLocalToHostBytes(d, n); }
    uint32_t ReadVram(uint32_t p, uint32_t b, uint32_t w, uint32_t x, uint32_t y) const override
    { auto *s = const_cast<Perender *>(this); s->pesan(J_BALIK, 0); s->terbit(); s->tuntas(); return m_cpu.ReadVram(p, b, w, x, y); }
    void WriteVram(uint32_t p, uint32_t b, uint32_t w, uint32_t x, uint32_t y, uint32_t v) override
    { const uint32_t a[6] = {p, b, w, x, y, v}; std::memcpy(pesan(J_TULIS, sizeof a), a, sizeof a); terbit(); }
    void SnapshotVram(std::vector<uint8_t> &o) const override
    { auto *s = const_cast<Perender *>(this); s->pesan(J_BALIK, 0); s->terbit(); s->tuntas(); m_cpu.SnapshotVram(o); }
    GSTransferSnapshot GetTransferSnapshot() const override { const_cast<Perender *>(this)->tuntas(); return m_cpu.GetTransferSnapshot(); }

private:
    struct Rujuk { const uint8_t *d; uint64_t n, cek; };
    uint64_t m_rujukKirim = 0; std::atomic<uint64_t> m_rujukSelesai{0}, m_rujukDitunggu{~0ull};
    // Gudang isi unggahan. Game PS2 mengirim ulang tekstur yang sama tiap frame; di sini cukup sidiknya yang dihitung ulang.
    struct Isi { uint64_t sidik; uint32_t n; std::atomic<int> pakai{0}; uint64_t kapan; std::unique_ptr<uint8_t[]> d; };
    std::unordered_map<uint64_t, std::unique_ptr<Isi>> m_gudang; size_t m_gudangByte = 0; uint64_t m_gudangJam = 0;
    static size_t batasGudang()
    {
#ifdef GSVK_UJI_LAMBAT
        static const size_t b = std::getenv("GSVK_GUDANG") ? size_t(std::atoi(std::getenv("GSVK_GUDANG"))) << 20 : size_t(64) << 20; return b;
#else
        return size_t(64) << 20;
#endif
    }
    std::mutex m_kunciGudang;                         // diisi thread grafis (isi besar) dan thread GS (isi di dalam paket)
    Isi *simpanIsi(const uint8_t *d, uint32_t n)
    {
        const uint64_t h = sidikCepat(d, n); std::lock_guard<std::mutex> kunci(m_kunciGudang); auto &s = m_gudang[h]; ++m_gudangJam;
        if (!s) {
            s = std::make_unique<Isi>(); s->sidik = h; s->n = n; s->d.reset(new uint8_t[n]); std::memcpy(s->d.get(), d, n); s->kapan = m_gudangJam; m_gudangByte += n;
            Isi *baru = s.get(); baru->pakai.fetch_add(1, std::memory_order_relaxed);
            if (m_gudangByte > batasGudang()) {                                          // buang yang paling lama tidak dipakai dan tidak dirujuk VRAM
                std::vector<Isi *> u; for (auto &[k, v] : m_gudang) if (v->pakai.load(std::memory_order_acquire) == 0) u.push_back(v.get());
                std::sort(u.begin(), u.end(), [](Isi *a, Isi *b) { return a->kapan < b->kapan; });
                for (Isi *i : u) { if (m_gudangByte < batasGudang() * 5 / 8) break; m_gudangByte -= i->n; m_gudang.erase(i->sidik); }
            }
            return baru;
        }
        s->kapan = m_gudangJam; s->pakai.fetch_add(1, std::memory_order_relaxed); return s.get();
    }
    // Uji efek: GSVK_UJI=dir:vsync,vsync,... Mulai 3 vblank sebelumnya, VRAM disalin ke GS perangkat lunak yang lalu menerima
    // perintah yang sama persis; hasil tampilannya disimpan sebagai acuan (dir/<vsync>_acuan.ppm).
    std::unique_ptr<GSCpuBackend> m_uji; GSDrawState m_ujiSt{}; std::vector<uint8_t> m_ujiVram; std::vector<uint64_t> m_ujiDaftar; std::string m_ujiDir; bool m_ujiBaca = false;
    void uji(const GSPresentationRequest &q)
    {
        if (!m_ujiBaca) { m_ujiBaca = true; if (const char *e = std::getenv("GSVK_UJI")) { const std::string s = e; const size_t c = s.find(':'); m_ujiDir = s.substr(0, c); for (size_t i = c; i != std::string::npos && i + 1 < s.size(); i = s.find(',', i + 1)) m_ujiDaftar.push_back(std::strtoull(&s[i + 1], nullptr, 10)); } }
        if (m_ujiDaftar.empty()) return;
        const uint64_t t = m_ujiDaftar.front();
        if (!m_uji && q.vsyncTick + 3 >= t) { SnapshotVram(m_ujiVram); m_uji = std::make_unique<GSCpuBackend>(); m_uji->Initialize(m_ujiVram.data(), uint32_t(m_ujiVram.size())); m_ujiSt = m_st; }
        else if (m_uji && q.vsyncTick >= t) {
            m_uji->Flush(); m_uji->Sync(GSSyncReason::Presentation); PresentationFrame f = m_uji->Present(q);
            if (f) { char n[512]; std::snprintf(n, 512, "%s/%05llu_acuan.ppm", m_ujiDir.c_str(), (unsigned long long)t); if (FILE *o = std::fopen(n, "wb")) { std::fprintf(o, "P6\n%u %u\n255\n", f.width, f.height); for (uint32_t y = 0; y < f.height; ++y) for (uint32_t x = 0; x < f.width; ++x) std::fwrite(&f.pixels[(y * 640 + x) * 4], 1, 3, o); std::fclose(o); } }
            m_uji.reset(); m_ujiDaftar.erase(m_ujiDaftar.begin());
        }
    }
    // ---- antrean satu penulis satu pembaca ----
    static constexpr uint32_t RING = 4u << 20;       // satu frame ramai 1,75 MB dan pengirim paling jauh satu frame di depan
    std::vector<uint8_t> m_ring; std::atomic<uint64_t> m_tulis{0}, m_baca{0}; uint64_t m_siap = 0, m_dikirim = 0; std::atomic<uint64_t> m_tampil{0};
    std::atomic<bool> m_tidur{false}, m_henti{false}; std::mutex m_kunci; std::condition_variable m_cv, m_cvHabis; std::thread m_utas;
    void bangun() { std::lock_guard<std::mutex> l(m_kunci); m_cv.notify_one(); }
    uint8_t *pesan(uint32_t jenis, size_t n)
    {
        const uint32_t besar = uint32_t((n + sizeof(Kepala) + 7) & ~size_t(7)); uint64_t t = m_siap;
        const uint32_t sisa = RING - uint32_t(t % RING);
        // Mulai lagi dari depan bila tidak muat sampai ujung, atau bila antrean sudah habis dibaca: bagian depan masih ada di
        // cache, sedangkan berjalan terus sepanjang cincin berarti selalu menulis dan membaca RAM dingin.
        if (sisa < besar + sizeof(Kepala) || (RING - sisa >= (768u << 10) && m_baca.load(std::memory_order_acquire) == t)) {
            ruang(t + sisa); *reinterpret_cast<Kepala *>(&m_ring[t % RING]) = {J_LOMPAT, sisa}; t += sisa;
        }
        ruang(t + besar);
        auto *k = reinterpret_cast<Kepala *>(&m_ring[t % RING]); *k = {jenis, besar}; m_siap = t + besar;
        return reinterpret_cast<uint8_t *>(k + 1);
    }
    void ruang(uint64_t sampai)
    {
        if (sampai - m_baca.load(std::memory_order_acquire) <= RING) return;
        sebar();
        std::unique_lock<std::mutex> l(m_kunci); m_cv.notify_one();
        while (sampai - m_baca.load(std::memory_order_acquire) > RING) m_cvHabis.wait_for(l, std::chrono::milliseconds(1));
    }
    // Perintah diserahkan ke thread GS per 64 KB, bukan per primitif: tiap penyerahan memindahkan baris cache antarinti dan
    // bisa membangunkan thread lewat kernel. Akhir frame dan sinkronisasi selalu menyerahkan semuanya.
    uint64_t m_terbit = 0;
    bool m_adaStrip = false;                          // thread grafis: segitiga strip terakhir sudah dikirim utuh
    GSVertex m_tiga[3]{};                             // thread GS: tiga titik strip terakhir
    bool m_lebar = false; const GsvkProfil::Potong *m_petaAkhir = nullptr; static constexpr double m_zDepan = 65534;          // Z16 maksimum: bidang gambar 2D
    void sebar() { if (m_siap == m_terbit) return; m_terbit = m_siap; m_tulis.store(m_siap, std::memory_order_seq_cst); if (m_tidur.load(std::memory_order_seq_cst)) bangun(); }
    void terbit() { if (m_siap - m_terbit >= (64u << 10)) sebar(); }
    void tuntas()
    {
        if (std::this_thread::get_id() == m_utas.get_id()) return;
        sebar(); const uint64_t t = m_siap;
        if (m_baca.load(std::memory_order_acquire) >= t) return;
        std::unique_lock<std::mutex> l(m_kunci); m_cv.notify_one();
        while (m_baca.load(std::memory_order_acquire) < t) m_cvHabis.wait_for(l, std::chrono::milliseconds(1));
    }
    void lari()
    {
        uint64_t b = 0;
        for (;;) {
            uint64_t t = m_tulis.load(std::memory_order_acquire);
            if (t == b) {
                std::unique_lock<std::mutex> l(m_kunci); m_cvHabis.notify_all(); m_tidur.store(true, std::memory_order_seq_cst);
                while (m_tulis.load(std::memory_order_seq_cst) == b && !m_henti) m_cv.wait_for(l, std::chrono::milliseconds(20));
                m_tidur.store(false, std::memory_order_seq_cst); if (m_henti) return; continue;
            }
            const auto w0 = std::chrono::steady_clock::now();
#ifdef GSVK_UJI_LAMBAT
            static const int lambat = std::getenv("GSVK_LAMBAT") ? std::atoi(std::getenv("GSVK_LAMBAT")) : 0;       // us per putaran
            if (lambat) std::this_thread::sleep_for(std::chrono::microseconds(lambat));
#endif
            while (b < t) {
                const Kepala k = *reinterpret_cast<const Kepala *>(&m_ring[b % RING]);
                kerjakan(k.jenis, &m_ring[b % RING] + sizeof(Kepala)); b += k.n; m_baca.store(b, std::memory_order_release);
            }
            H.detikGs += std::chrono::duration<double>(std::chrono::steady_clock::now() - w0).count();
        }
    }

    // ---- sisi thread GS ----
    struct Paket { void (*olah)(void *, const uint8_t *, uint32_t); void *siapa; uint64_t n; };
    bool m_langsung = false, m_lewatGs = false;       // thread GS sedang mengolah paket; penerjemah memanggil kami dari thread ini
    const bool m_ujiAda = std::getenv("GSVK_UJI") != nullptr;
    bool m_lewatKini = false; GsvkAturan m_r; const int S; GSCpuBackend m_cpu; uint8_t *m_vram = nullptr; Clut m_clut;
    GSDrawState m_st{}; bool m_siapkan = true, m_lewat = false;
    std::vector<std::unique_ptr<Target>> m_target; Target *m_milik[HALAMAN]{}; bool m_sama[HALAMAN]{}; uint32_t m_gen[HALAMAN]{}, m_genKini = 0;
    std::unordered_map<uint64_t, std::unique_ptr<Tekstur>> m_tekstur; uint64_t m_byteTekstur = 0;
    Gambar m_putih; uint32_t m_palet[256]; uint64_t m_kunciPalet = 0, m_sidikPalet = 0;
    GSTransferCommand m_trx{}; bool m_trxAktif = false;

    void muatClut(const GSTex0Reg &t, const GSTexClutReg &c)
    {
        unggahSelesai();
            if (!terindeks(t.psm) || t.cld == 0 || t.cld > 5) return;
            uint64_t kc = uint64_t(t.csa) << 8 ^ uint64_t(t.cpsm) << 16 ^ uint64_t(t.csm) << 24 ^ uint64_t(terindeks4(t.psm)) << 25 ^ uint64_t(c.cbw) << 32 ^ uint64_t(c.cou) << 40 ^ uint64_t(c.cov) << 48; bool milikGpu = false;
            if (t.csm == 0 && t.cld == 1) {
                tiapBlok(t.cpsm, t.cbp, 1, 0, 0, 15, terindeks4(t.psm) ? 1 : 15, [&](uint32_t i, int, int) { kc = (kc ^ m_blok[i % m_blok.size()].sidik) * 0x9E3779B97F4A7C15ull; kc ^= kc >> 31; Target *g = m_milik[i / 32 % HALAMAN]; milikGpu |= g && !m_sama[i / 32 % HALAMAN]; });
                if (!milikGpu && kc == m_clutTerakhir) return;
                m_clutTerakhir = milikGpu ? 0 : kc;
            } else m_clutTerakhir = 0;
            pastikanVram(t.cpsm, t.cbp, t.csm ? std::max<uint32_t>(c.cbw, 1) : 1, 0, 0, 15, 15); if (m_clut.muat(m_vram, t, c)) m_siapkan = true; 
    }
    void kerjakan(uint32_t j, const uint8_t *p)
    {
        switch (j) {
        case J_KEADAAN: std::memcpy(&m_st, p, sizeof m_st); m_siapkan = true; break;
        case J_PRIM: { const GSVertex *v = reinterpret_cast<const GSVertex *>(p + 8); if (p[0] == 3 && p[1] == GS_PRIM_TRISTRIP) std::memcpy(m_tiga, v, sizeof m_tiga); prim(v, p[0], GSPrimType(p[1]), p[2]); break; }
        case J_SAMBUNG: m_tiga[0] = m_tiga[1]; m_tiga[1] = m_tiga[2]; std::memcpy(&m_tiga[2], p, sizeof(GSVertex)); prim(m_tiga, 3, GS_PRIM_TRISTRIP, true); break;
        case J_CLUT: { GSTex0Reg t; GSTexClutReg c; std::memcpy(&t, p, sizeof t); std::memcpy(&c, p + sizeof t, sizeof c); muatClut(t, c); break; }
        case J_TRX: unggahSelesai(); std::memcpy(&m_trx, p, sizeof m_trx); transfer(); break;
        case J_DATA: { uint32_t n; std::memcpy(&n, p, 4); data(p + 4, n); break; }
        case J_PAKET: { Paket k; std::memcpy(&k, p, sizeof k); m_langsung = true; k.olah(k.siapa, p + sizeof k, uint32_t(k.n)); m_langsung = false; break; }
        case J_ISI: { Isi *i; std::memcpy(&i, p, sizeof i); isiMasuk(i); i->pakai.fetch_sub(1, std::memory_order_release); break; }
        case J_RUJUK: {
            Rujuk r; std::memcpy(&r, p, sizeof r); Isi *i = simpanIsi(r.d, uint32_t(r.n));
#ifdef GSVK_UJI_LAMBAT
            if (r.cek) { static uint64_t n = 0, beda = 0; ++n; if ((i->sidik | 1) != r.cek) { ++beda; if (beda < 40) catat("[cekrujuk] beda: %p %llu byte", (const void *)r.d, (unsigned long long)r.n); } if (n % 20000 == 0) catat("[cekrujuk] %llu isi, %llu beda", (unsigned long long)n, (unsigned long long)beda); }
#endif
            isiMasuk(i); i->pakai.fetch_sub(1, std::memory_order_release); if (m_rujukSelesai.fetch_add(1, std::memory_order_seq_cst) + 1 == m_rujukDitunggu.load(std::memory_order_seq_cst)) { std::lock_guard<std::mutex> l(m_kunci); m_cvHabis.notify_all(); } break; }
        case J_TAMPIL: { GSPresentationRequest q; std::memcpy(&q, p, sizeof q); unggahSelesai(); tampil(q, p[sizeof q]); m_lewatGs = p[sizeof q + 1]; m_tampil.fetch_add(1, std::memory_order_release); m_cvHabis.notify_all(); break; }
        case J_HAPUS: { GSContext c; uint32_t w; std::memcpy(&c, p, sizeof c); std::memcpy(&w, p + sizeof c, 4); hapus(c, w); break; }
        case J_TULIS: { uint32_t a[6]; std::memcpy(a, p, sizeof a); wujud(a[0], a[1], a[2], a[3], a[4], a[3], a[4]); m_cpu.WriteVram(a[0], a[1], a[2], a[3], a[4], a[5]); vramBerubah(a[0], a[1], a[2], a[3], a[4], 1, 1); m_siapkan = true; break; }
        case J_BALIK: unggahSelesai(); for (auto &t : m_target) balik(*t); wujudSemua(); break;
        }
    }

    // ---- isi VRAM yang ditunda ----
    // Tiap blok 256 byte punya sidik isi. Unggahan utuh hanya mencatat sidik dan rujukan; byte-nya baru ditulis ke VRAM
    // bila CPU benar-benar membacanya (tekstur baru, CLUT, transfer balik).
    struct Unggah { Isi *isi; uint32_t psm, lebar; int sisa; };
    struct Blok { uint64_t sidik = 0; Unggah *u = nullptr; uint16_t bx = 0, by = 0; };
    std::vector<Blok> m_blok = std::vector<Blok>(VRAM_BYTE / 256); std::vector<Unggah *> m_bebas; uint64_t m_sidikUnik = 1; bool m_trxCpu = false;
    void lepasBlok(Blok &b) { if (Unggah *u = b.u) { b.u = nullptr; if (--u->sisa == 0) { u->isi->pakai.fetch_sub(1, std::memory_order_release); m_bebas.push_back(u); } } }
    void wujudBlok(uint32_t i) { Blok &b = m_blok[i % m_blok.size()]; if (b.u) { tulisBlok(m_vram, b.u->psm, i, b.u->isi->d.get(), b.u->lebar, b.bx, b.by); lepasBlok(b); } }
    template <class F> static void tiapBlok(uint32_t psm, uint32_t blok, uint32_t bw, int x0, int y0, int x1, int y1, F &&f)
    {
        const UkuranBlok u = ukuranBlok(psm); const int geser = psm == GS_PSM_T4 ? 9 : 8;
        for (int y = y0 >> u.tinggi << u.tinggi; y <= y1; y += 1 << u.tinggi) for (int x = x0 >> u.lebar << u.lebar; x <= x1; x += 1 << u.lebar) f(alamat(psm, blok, bw, x, y) >> geser, x, y);
    }
    void wujud(uint32_t psm, uint32_t blok, uint32_t bw, int x0, int y0, int x1, int y1) { tiapBlok(psm, blok, bw, x0, y0, x1, y1, [&](uint32_t i, int, int) { wujudBlok(i); }); }
    void wujudSemua() { for (uint32_t i = 0; i < m_blok.size(); ++i) wujudBlok(i); }
    void isiMasuk(Isi *isi)
    {
        const auto &b = m_trx.bitbltbuf; const int x = m_trx.trxpos.dsax, y = m_trx.trxpos.dsay, w = m_trx.trxreg.rrw, h = m_trx.trxreg.rrh; const uint32_t psm = b.dpsm, bw = std::max<uint32_t>(b.dbw, 1);
        const UkuranBlok u = ukuranBlok(psm); const int mx = (1 << u.lebar) - 1, my = (1 << u.tinggi) - 1; const uint32_t bit = format(psm).bit;
        const bool utuh = m_trxAktif && !m_trxCpu && w && h && !((x | w) & mx) && !((y | h) & my) && uint64_t(w) * h * bit / 8 == isi->n && psm != GS_PSM_CT24 && psm != GS_PSM_Z24 && psm != GS_PSM_T8H && psm != GS_PSM_T4HL && psm != GS_PSM_T4HH;
        if (!utuh) { data(isi->d.get(), isi->n); return; }
        Unggah *g; if (m_bebas.empty()) g = new Unggah; else { g = m_bebas.back(); m_bebas.pop_back(); }
        *g = {isi, psm, uint32_t(w), 1}; isi->pakai.fetch_add(1, std::memory_order_relaxed);
        tiapBlok(psm, b.dbp, bw, x, y, x + w - 1, y + h - 1, [&](uint32_t i, int px, int py) {
            Blok &k = m_blok[i % m_blok.size()]; lepasBlok(k); k.u = g; k.bx = uint16_t(px - x); k.by = uint16_t(py - y); ++g->sisa;
            k.sidik = (isi->sidik ^ (uint64_t(k.by) << 16 | k.bx) * 0x9E3779B97F4A7C15ull ^ uint64_t(psm) << 56) * 0xC2B2AE3D27D4EB4Full;
        });
        if (--g->sisa == 0) { isi->pakai.fetch_sub(1, std::memory_order_release); m_bebas.push_back(g); }
        m_trxLazy = true; unggahSelesai();
    }
    bool m_trxLazy = false; uint64_t m_clutTerakhir = 0;
    void data(const uint8_t *d, uint32_t n)                                          // jalur biasa: potongan atau bentuk yang tidak pas blok
    {
        if (!m_trxAktif) return;
        if (!m_trxCpu) { const auto &b = m_trx.bitbltbuf; m_trxCpu = true; if (m_trx.trxreg.rrw && m_trx.trxreg.rrh) wujud(b.dpsm, b.dbp, std::max<uint32_t>(b.dbw, 1), m_trx.trxpos.dsax, m_trx.trxpos.dsay, m_trx.trxpos.dsax + m_trx.trxreg.rrw - 1, m_trx.trxpos.dsay + m_trx.trxreg.rrh - 1); m_cpu.BeginTransfer(m_trx); }
        m_cpu.UploadImage(d, n); m_siapkan = true;
    }

    // ---- VRAM <-> target ----
    static uint32_t blokDasar(const Target &t) { return t.fbp * 32u; }
    void unggahSelesai()
    {
        if (!m_trxAktif) return;
        m_trxAktif = false; const auto &b = m_trx.bitbltbuf;
        vramBerubah(b.dpsm, b.dbp, std::max<uint32_t>(b.dbw, 1), m_trx.trxpos.dsax, m_trx.trxpos.dsay, m_trx.trxreg.rrw, m_trx.trxreg.rrh);
        m_siapkan = true;
    }
    void vramBerubah(uint32_t psm, uint32_t blok, uint32_t bw, int x, int y, int w, int h)
    {
        if (w <= 0 || h <= 0) return;
        ++m_genKini; tandai();
        if (!m_trxLazy) tiapBlok(psm, blok, bw, x, y, x + w - 1, y + h - 1, [&](uint32_t i, int, int) { Blok &k = m_blok[i % m_blok.size()]; lepasBlok(k); k.sidik = ++m_sidikUnik; });
        m_trxLazy = false;
        tiapHalaman(psm, blok, bw, x, y, x + w - 1, y + h - 1, [&](uint32_t p) {
            m_gen[p] = m_genKini; Target *t = m_milik[p];
            if (!t) return;
            const uint32_t d = blok / 32u - t->fbp;
            const bool cocok = !t->z && blok % 32u == 0 && bw == t->fbw && format(psm).bit == format(t->psm).bit && !terindeks(psm) && d % t->fbw == 0;
            if (cocok) {                                       // sebagian target ditimpa CPU: muat persegi itu saja
                const int dy = int(d / t->fbw) << format(t->psm).tinggi; const Kotak k{x, y + dy, x + w - 1, y + dy + h - 1};
                if (t->tunda.empty() || std::memcmp(&t->tunda.back(), &k, sizeof k)) t->tunda.push_back(k);
                const uint32_t i = (p - t->fbp) % HALAMAN; if (i < t->gen.size()) t->gen[i] = m_genKini;
            } else m_milik[p] = nullptr;
        });
    }
    // CPU akan membaca area ini: kembalikan dulu isi yang hanya ada di GPU.
    void pastikanVram(uint32_t psm, uint32_t blok, uint32_t bw, int x0, int y0, int x1, int y1)
    {
        tandai(); std::vector<Target *> perlu;
        tiapHalaman(psm, blok, bw, x0, y0, x1, y1, [&](uint32_t p) { Target *t = m_milik[p]; if (t && !m_sama[p] && std::find(perlu.begin(), perlu.end(), t) == perlu.end()) perlu.push_back(t); });
        for (Target *t : perlu) balik(*t);
        wujud(psm, blok, bw, x0, y0, x1, y1);
    }
    void balik(Target &t)
    {
        tandai(); int hal0 = HALAMAN, hal1 = -1;
        for (uint32_t i = 0; i < t.gen.size(); ++i) { const uint32_t p = (t.fbp + i) % HALAMAN; if (m_milik[p] == &t && !m_sama[p]) { hal0 = std::min<int>(hal0, i); hal1 = i; } }
        if (hal1 < 0) return;
        if (t.z) { if (sekali("balik-z")) catat("[gsvk] kedalaman fbp %x dibaca CPU: belum didukung", t.fbp); return; }
        ++H.bacaBalik; char kn[64]; std::snprintf(kn, 64, "balik %x %u", t.fbp, t.fbw);
        if (sekali(kn)) catat("[gsvk] baca balik target %x fbw %u psm %x", t.fbp, t.fbw, t.psm);
        const int tb = 1 << format(t.psm).tinggi, y0 = hal0 / int(t.fbw) * tb, y1 = std::min(t.h, (hal1 / int(t.fbw) + 1) * tb), n = y1 - y0;
        akhiriPass(); bantu(t); VkCommandBuffer c = cmdUtama();
        tataLetak(c, t.g, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        tataLetak(c, t.bantu, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageBlit b{}; b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.srcOffsets[0] = {0, y0 * S, 0}; b.srcOffsets[1] = {t.w * S, y1 * S, 1}; b.dstOffsets[0] = {0, y0, 0}; b.dstOffsets[1] = {t.w, y1, 1};
        vkCmdBlitImage_(c, t.g.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.bantu.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_NEAREST);
        tataLetak(c, t.g, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        tataLetak(c, t.bantu, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        const Kepingan k = ambil(VkDeviceSize(t.w) * n * 4);
        VkBufferImageCopy r{}; r.bufferOffset = k.awal; r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; r.imageOffset = {0, y0, 0}; r.imageExtent = {uint32_t(t.w), uint32_t(n), 1};
        vkCmdCopyImageToBuffer_(c, t.bantu.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, k.buf, 1, &r);
        kirim(true); m_vb = {}; m_ib = {};
        const uint32_t *s = reinterpret_cast<const uint32_t *>(k.p); const bool e = enambelas(t.psm);
        for (uint32_t i = 0; i < t.gen.size(); ++i) { const uint32_t p = (t.fbp + i) % HALAMAN; if (m_milik[p] == &t && !m_sama[p]) for (uint32_t j = 0; j < 32; ++j) { wujudBlok(p * 32 + j); m_blok[p * 32 + j].sidik = ++m_sidikUnik; } }
        for (int y = y0; y < y1; ++y) for (int x = 0; x < t.w; ++x) {
            const uint32_t hal = (t.fbp + (y / tb) * t.fbw + (x >> 6)) % HALAMAN;
            if (m_milik[hal] != &t) continue;
            const uint32_t v = s[size_t(y - y0) * t.w + x], al = std::min(((v >> 24) * 128u + 127u) / 255u, 255u), at = alamat(t.psm, blokDasar(t), t.fbw, x, y);
            if (e) { const uint16_t h = uint16_t((v >> 3 & 31) | (v >> 11 & 31) << 5 | (v >> 19 & 31) << 10 | (al >= 128 ? 0x8000 : 0)); std::memcpy(m_vram + at, &h, 2); }
            else if (t.psm == GS_PSM_CT24) std::memcpy(m_vram + at, &v, 3);
            else { const uint32_t o = (v & 0xFFFFFF) | al << 24; std::memcpy(m_vram + at, &o, 4); }
        }
        ++m_genKini;
        for (uint32_t i = 0; i < t.gen.size(); ++i) { const uint32_t p = (t.fbp + i) % HALAMAN; if (m_milik[p] == &t && !m_sama[p]) { m_sama[p] = true; m_gen[p] = m_genKini; t.gen[i] = m_genKini; } }
    }
    void bantu(Target &t)
    {
        if (!t.bantu) t.bantu = gambarBaru(t.w, t.h, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    }
    void muat(Target &t, Kotak k)                              // VRAM -> target
    {
        k.x0 = std::max(k.x0, 0); k.y0 = std::max(k.y0, 0); k.x1 = std::min(k.x1, t.w - 1); k.y1 = std::min(k.y1, t.h - 1);
        if (k.kosong()) return;
        if (t.z) { if (sekali("muat-z")) catat("[gsvk] kedalaman fbp %x diisi CPU: diabaikan", t.fbp); return; }
        akhiriPass(); bantu(t); const uint32_t w = k.x1 - k.x0 + 1, h = k.y1 - k.y0 + 1; VkCommandBuffer c = cmdUtama();
        wujud(t.psm, blokDasar(t), t.fbw, k.x0, k.y0, k.x1, k.y1);
        const Kepingan b = ambil(VkDeviceSize(w) * h * 4); uint8_t lo, hi; const GSTexaReg tx{128, false, 128};
        std::vector<uint32_t> tmp(size_t(w) * h);
        bacaTekstur(m_vram, t.psm, blokDasar(t), t.fbw, k.x0, k.y0, w, h, nullptr, enambelas(t.psm) ? GSTexaReg{0, false, 128} : tx, tmp.data(), lo, hi);
        for (uint32_t &v : tmp) { const uint32_t a = std::min((v >> 24) * 255u / 128u, 255u); v = (v & 0xFFFFFF) | a << 24; }
        std::memcpy(b.p, tmp.data(), tmp.size() * 4);
        tataLetak(c, t.bantu, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy r{}; r.bufferOffset = b.awal; r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; r.imageOffset = {k.x0, k.y0, 0}; r.imageExtent = {w, h, 1};
        vkCmdCopyBufferToImage_(c, b.buf, t.bantu.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
        tataLetak(c, t.bantu, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        tataLetak(c, t.g, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageBlit bl{}; bl.srcSubresource = bl.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        bl.srcOffsets[0] = {k.x0, k.y0, 0}; bl.srcOffsets[1] = {k.x1 + 1, k.y1 + 1, 1}; bl.dstOffsets[0] = {k.x0 * S, k.y0 * S, 0}; bl.dstOffsets[1] = {(k.x1 + 1) * S, (k.y1 + 1) * S, 1};
        vkCmdBlitImage_(c, t.bantu.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.g.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_NEAREST);
        tataLetak(c, t.g, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        ++t.versi;
    }
    void buatGambar(Target &t)
    {
        akhiriPass(); const bool z = t.z; Gambar lama = t.g; const int hl = lama.h;
        t.g = gambarBaru(t.w * S, t.h * S, z ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
            (z ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT), z ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT);
        VkCommandBuffer c = cmdUtama(); const VkImageAspectFlags as = z ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT; const VkImageSubresourceRange rg{as, 0, 1, 0, 1};
        const VkImageLayout diam = z ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        tataLetak(c, t.g, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, as);
        if (z) { VkClearDepthStencilValue v{}; vkCmdClearDepthStencilImage_(c, t.g.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &v, 1, &rg); }
        else { VkClearColorValue v{}; vkCmdClearColorImage_(c, t.g.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &v, 1, &rg); }
        if (lama) {
            tataLetak(c, t.g, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, as);
            tataLetak(c, lama, diam, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, as);
            VkImageCopy r{}; r.srcSubresource = r.dstSubresource = {as, 0, 0, 1}; r.extent = {uint32_t(t.w * S), uint32_t(hl), 1};
            vkCmdCopyImage_(c, lama.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.g.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r); buangFb(lama.nomor); gambarBuang(lama);
        }
        tataLetak(c, t.g, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, diam, as);
        gambarBuang(t.bantu); gambarBuang(t.salin); t.versiSalin = 0; ++t.versi;
    }
    Target &target(bool z, uint32_t fbp, uint32_t fbw, uint32_t psm, int tinggi)
    {
        const Format f = format(psm); fbw = std::max(fbw, 1u); const int tb = 1 << f.tinggi; Target *t = nullptr;
        for (auto &x : m_target) if (x->z == z && x->fbp == fbp && x->fbw == fbw && format(x->psm).bit == f.bit) { t = x.get(); break; }
        tinggi = std::clamp((tinggi + tb - 1) / tb * tb, tb, std::clamp(int((HALAMAN - fbp % HALAMAN) / fbw) * tb, tb, 1024));   // tidak melewati ujung VRAM
        if (!t) {
            m_target.push_back(std::make_unique<Target>()); t = m_target.back().get(); t->z = z; t->fbp = fbp; t->fbw = fbw; t->w = fbw * 64; t->h = tinggi;
            t->psm = psm; t->gen.assign(size_t(tinggi / tb) * fbw, 0); buatGambar(*t);
            catat("[gsvk] target %s fbp %x fbw %u psm %x %dx%d", z ? "Z" : "warna", fbp, fbw, psm, t->w, tinggi);
        } else if (t->h < tinggi) { t->h = tinggi; t->gen.resize(size_t(tinggi / tb) * fbw, 0); buatGambar(*t); }
        t->psm = psm;
        return *t;
    }
    // Pastikan target memuat isi VRAM terbaru untuk baris 0..tinggi-1.
    void segarkan(Target &t, int tinggi)
    {
        if (!t.tunda.empty()) { std::vector<Kotak> k; k.swap(t.tunda); for (const Kotak &x : k) muat(t, x); }
        const int tb = 1 << format(t.psm).tinggi; Kotak k = KOSONG;
        for (uint32_t i = 0; i < t.gen.size() && int(i / t.fbw) * tb < tinggi; ++i) {
            const uint32_t p = (t.fbp + i) % HALAMAN;
            if (m_milik[p] == &t || t.gen[i] == m_gen[p]) continue;
            t.gen[i] = m_gen[p];
            if (!m_milik[p]) { const int x = int(i % t.fbw) * 64, y = int(i / t.fbw) * tb; k.gabung({x, y, x + 63, y + tb - 1}); }
        }
        if (!k.kosong()) muat(t, k);
    }
    void transfer()
    {
        const auto &b = m_trx.bitbltbuf; const int w = m_trx.trxreg.rrw, h = m_trx.trxreg.rrh;
        if (m_trx.direction == 0) { m_trxAktif = true; m_trxCpu = false; return; }
        if (m_trx.direction > 2 || !w || !h) { m_cpu.BeginTransfer(m_trx); return; }
        const uint32_t sbw = std::max<uint32_t>(b.sbw, 1), dbw = std::max<uint32_t>(b.dbw, 1); const int sx = m_trx.trxpos.ssax, sy = m_trx.trxpos.ssay, dx = m_trx.trxpos.dsax, dy = m_trx.trxpos.dsay;
        tandai();
        if (m_trx.direction == 2 && !m_trx.trxpos.dir && format(b.spsm).bit == format(b.dpsm).bit && !terindeks(b.spsm) && !(b.spsm & 0x30) && !(b.dpsm & 0x30) && b.sbp % 32 == 0 && b.dbp % 32 == 0) {
            Target *s = m_milik[b.sbp / 32 % HALAMAN];
            if (s && !s->z && s->fbp == b.sbp / 32 && s->fbw == sbw && sy + h <= s->h) {      // GPU -> GPU
                Target &d = target(false, b.dbp / 32, dbw, b.dpsm, dy + h); segarkan(*s, s->h); segarkan(d, dy + h);
                if (&d != s) {
                    akhiriPass(); VkCommandBuffer c = cmdUtama();
                    tataLetak(c, s->g, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); tataLetak(c, d.g, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                    VkImageCopy r{}; r.srcSubresource = r.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; r.srcOffset = {sx * S, sy * S, 0}; r.dstOffset = {dx * S, dy * S, 0};
                    r.extent = {uint32_t(std::min({w, s->w - sx, d.w - dx}) * S), uint32_t(h * S), 1};
                    vkCmdCopyImage_(c, s->g.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d.g.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
                    tataLetak(c, s->g, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); tataLetak(c, d.g, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    milikkan(d, {dx, dy, dx + w - 1, dy + h - 1}); ++d.versi; m_siapkan = true; return;
                }
            }
        }
        pastikanVram(b.spsm, b.sbp, sbw, sx, sy, sx + w - 1, sy + h - 1);
        m_cpu.BeginTransfer(m_trx);
        if (m_trx.direction == 2) { vramBerubah(b.dpsm, b.dbp, dbw, dx, dy, w, h); m_siapkan = true; }
    }

    // ---- tekstur ----
    struct Sumber { VkImageView view; uint64_t nomor; int w, h; uint8_t amin, amax, rt; float gx, gy; bool repU, repV; };
    static bool dalam(const Target &t, const GSTex0Reg &x, int &gx, int &gy)
    {
        if (t.z || x.tbp0 % 32 || x.tbw != t.fbw) return false;
        const uint32_t d = (x.tbp0 / 32 - t.fbp) % HALAMAN;
        if (d >= t.gen.size()) return false;
        gx = int(d % t.fbw) * 64; gy = int(d / t.fbw) << format(t.psm).tinggi; return true;
    }
    Sumber cariTekstur(int w, int h, Target *kini)
    {
        const GSTex0Reg &x = m_st.context.tex0; const uint32_t bw = std::max<uint32_t>(x.tbw, 1); Target *gpu = nullptr;
        tiapHalaman(x.psm, x.tbp0, bw, 0, 0, w - 1, h - 1, [&](uint32_t p) { Target *t = m_milik[p]; if (t && !m_sama[p]) gpu = t; });
        int gx, gy;
        if (Target *t = m_milik[x.tbp0 / 32 % HALAMAN]; t && (gpu || (t == kini)) && !terindeks(x.psm) && dalam(*t, x, gx, gy) && format(x.psm).bit == format(t->psm).bit) {
            // Ukuran tekstur GS selalu pangkat dua (1024 untuk layar 448). Baris yang tidak pernah digambar GPU adalah memori
            // tekstur lain di bawah layar: memuatnya ulang tiap frame hanya membuang waktu.
            segarkan(*t, std::min(gy + h, t->lukis)); VkImageView v = t->g.view; uint64_t n = t->g.nomor;
            if (t == kini) { salin(*t); v = t->salin.view; n = t->salin.nomor; }
            return {v, n, t->w, t->h, 0, 255, uint8_t(x.psm == GS_PSM_CT24 ? 2 : 1), float(gx), float(gy), false, false};
        }
        if (gpu) {
            char k[96]; std::snprintf(k, 96, "tekstur tbp %x tbw %u psm %x dari target %x fbw %u psm %x", x.tbp0, bw, x.psm, gpu->fbp, gpu->fbw, gpu->psm);
            if (sekali(k)) catat("[gsvk] %s: lewat CPU", k);
            pastikanVram(x.psm, x.tbp0, bw, 0, 0, w - 1, h - 1);
        }
        // palet
        uint64_t sp = 0;
        if (terindeks(x.psm)) {
            const uint64_t kp = m_clut.versi << 40 ^ uint64_t(x.cpsm) << 32 ^ uint64_t(x.csa) << 24 ^ uint64_t(x.csm) << 23 ^ uint64_t(terindeks4(x.psm)) << 22 ^ uint64_t(m_st.texa.ta0) << 9 ^ uint64_t(m_st.texa.ta1) << 1 ^ m_st.texa.aem;
            if (kp != m_kunciPalet) { m_kunciPalet = kp; const unsigned n = terindeks4(x.psm) ? 16 : 256; m_clut.bentang(x, m_st.texa, m_palet, n); m_sidikPalet = sidik(m_palet, n * 4, n); }
            sp = m_sidikPalet;
        } else if (x.psm != GS_PSM_CT32) sp = uint64_t(m_st.texa.ta0) | uint64_t(m_st.texa.ta1) << 8 | uint64_t(m_st.texa.aem) << 16 | 1ull << 20;
        uint64_t si = (uint64_t(bw) << 40 ^ uint64_t(x.psm) << 32 ^ uint64_t(w) << 16 ^ uint64_t(h)) * 0x9E3779B97F4A7C15ull ^ sp;     // isi sama di alamat lain = gambar sama
        tiapBlok(x.psm, x.tbp0, bw, 0, 0, w - 1, h - 1, [&](uint32_t i, int, int) { si = (si ^ m_blok[i % m_blok.size()].sidik) * 0xC2B2AE3D27D4EB4Full; si ^= si >> 29; });
        auto &slot = m_tekstur[si];
        if (!slot) { wujud(x.psm, x.tbp0, bw, 0, 0, w - 1, h - 1); slot = std::make_unique<Tekstur>(); slot->isi = si; unggahTekstur(*slot, x, bw, w, h); }
        Tekstur *t = slot.get();
        t->pakai = H.frame;
        return {t->g.view, t->g.nomor, w, h, t->amin, t->amax, 0, 0, 0, true, true};
    }
    void unggahTekstur(Tekstur &t, const GSTex0Reg &x, uint32_t bw, int w, int h)
    {
        ++H.unggahTekstur; t.g = gambarBaru(w, h, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT); m_byteTekstur += size_t(w) * h * 4;
        const Kepingan b = ambil(VkDeviceSize(w) * h * 4); m_susun.resize(size_t(w) * h);
        bacaTekstur(m_vram, x.psm, x.tbp0, bw, 0, 0, w, h, m_palet, m_st.texa, m_susun.data(), t.amin, t.amax); std::memcpy(b.p, m_susun.data(), m_susun.size() * 4);
        VkCommandBuffer c = cmdMuat(); tataLetak(c, t.g, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy r{}; r.bufferOffset = b.awal; r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; r.imageExtent = {uint32_t(w), uint32_t(h), 1};
        vkCmdCopyBufferToImage_(c, b.buf, t.g.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
        tataLetak(c, t.g, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    std::vector<uint32_t> m_susun;
    void salin(Target &t)
    {
        if (t.versiSalin == t.versi) return;
        akhiriPass(); VkCommandBuffer c = cmdUtama(); const bool baru = !t.salin;
        if (baru) t.salin = gambarBaru(t.w * S, t.h * S, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        tataLetak(c, t.g, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); tataLetak(c, t.salin, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageCopy r{}; r.srcSubresource = r.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; r.extent = {uint32_t(t.w * S), uint32_t(t.h * S), 1};
        vkCmdCopyImage_(c, t.g.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.salin.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
        tataLetak(c, t.g, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); tataLetak(c, t.salin, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        t.versiSalin = t.versi;
    }

    // ---- keadaan -> kerja ----
    Kerja m_k{}; bool m_ada = false; Kotak m_kena = KOSONG; uint32_t m_nV = 0, m_nI = 0; uint8_t m_vaMin = 255, m_vaMax = 0;
    float m_ox = 0, m_oy = 0, m_zk = 0, m_zmaks = 1, m_tw = 1, m_th = 1; Kotak m_gunting{}; bool m_linear = false;
    void siapkan()
    {
        unggahSelesai(); m_siapkan = false; m_lewat = true; tandai();
        GSDrawState asli = m_st; if (m_r.profil && !m_r.profil->keadaan(m_st)) { m_st = asli; return; }
        const GSContext &x = m_st.context; const GSPrimReg &pr = m_st.prim;
        if (x.frame.fbw == 0 || x.scissor.x1 < x.scissor.x0 || x.scissor.y1 < x.scissor.y0) { m_st = asli; return; }
        Kerja k; std::memset(&k, 0, sizeof k); Pipa &p = k.p;
        const uint32_t fpsm = x.frame.psm; const bool f24 = fpsm == GS_PSM_CT24, fz = fpsm >= 0x30, f16 = enambelas(fpsm);
        // tulis warna
        uint8_t mask = 0; const uint32_t fm = f16 ? 0 : x.frame.fbmsk;
        for (int i = 0; i < 4; ++i) { const uint32_t b = f16 ? ((i < 3 ? x.frame.fbmsk >> (3 + 8 * i) & 31 : x.frame.fbmsk >> 31) ? (i < 3 ? (x.frame.fbmsk >> (3 + 8 * i) & 31) * 255 / 31 : 255) : 0) : fm >> (8 * i) & 255;
            if (b != 255) mask |= 1 << i; if (b && b != 255 && sekali("fbmsk")) catat("[gsvk] FBMSK sebagian %08x", x.frame.fbmsk); }
        if (f24) mask &= 7;
        // kedalaman
        const uint64_t test = x.test; const bool zte = test >> 16 & 1; const uint8_t zt = zte ? test >> 17 & 3 : 1; const bool ztulis = !x.zbuf.zmask && zte;
        if (zt == 0) { m_st = asli; return; }
        k.zmau = ztulis; p.adaZ = zt >= 2 || ztulis; p.ztst = zt;
        // uji alfa
        k.atst = test & 1 ? test >> 1 & 7 : 1; k.aref = test >> 4 & 255; k.afail = test >> 12 & 3; if (k.afail == 3 && fpsm != GS_PSM_CT32) k.afail = 1;
        if (mask == 0 && !ztulis) { m_st = asli; return; }
        p.mask = mask; p.fba = x.fba & 1;
        // blending: Cv = (A-B)*C + D, ditulis ulang menjadi Cs*a + Cd*b
        k.fix = 1.0f;
        if (pr.abe) {
            const int a = x.alpha & 3, b = x.alpha >> 2 & 3, d = x.alpha >> 6 & 3; int c = x.alpha >> 4 & 3; float fix = float(x.alpha >> 32 & 255) / 128.0f;
            if (c == 1 && f24) { c = 2; fix = 1.0f; }
            const int sF = (a == 0) - (b == 0), s1 = d == 0, dF = (a == 1) - (b == 1), d1 = d == 1;
            auto kode = [](int f1, int f) { return f == 0 ? (f1 ? 0 : 4) : f1 ? (f > 0 ? 3 : 2) : 1; };           // 0 satu, 1 F, 2 1-F, 3 1+F, 4 nol
            const int ks = kode(s1, sF), kd = kode(d1, dF); p.op = !s1 && sF < 0 ? 2 : !d1 && dF < 0 ? 1 : 0;      // 0 tambah, 1 Cs-Cd, 2 Cd-Cs
            p.blend = !(kd == 4 && c != 1 && ks == 0);
            if (p.blend) {
                if (kd == 3 && sekali("1+F")) catat("[gsvk] blend Cd*(1+F) didekati: alpha %llx", (unsigned long long)x.alpha);
                p.df = kd == 0 || kd == 3 ? 0 : kd == 4 ? 4 : (c == 0 ? 10 : c == 1 ? 20 : 30) + kd;
                if (c == 1) { p.sf = ks == 0 || ks == 3 ? 0 : ks == 4 ? 4 : 20 + ks; }
                else { p.kali = ks; p.ffix = c == 2 && ks && ks != 4; }
                if (c == 2) k.fix = std::min(fix, 1.0f);
                k.d.kabut[3] = fix;
            }
            if (m_st.pabe && sekali("pabe")) catat("[gsvk] PABE dipakai: diabaikan");
        }
        if ((m_st.colclamp & 1) == 0 && pr.abe && sekali("colclamp")) catat("[gsvk] COLCLAMP 0 dipakai: diabaikan");
        p.fge = pr.fge; k.d.kabut[0] = pr.fge ? m_st.fogR : 0; k.d.kabut[1] = pr.fge ? m_st.fogG : 0; k.d.kabut[2] = pr.fge ? m_st.fogB : 0;
        p.spr = pr.type == GS_PRIM_SPRITE;
        // target
        const int tinggi = x.scissor.y1 + 1; const uint32_t warna = fz ? fpsm & 0xF : fpsm;
        if (fz && sekali("fz")) catat("[gsvk] FRAME memakai format Z %x di fbp %x", fpsm, x.frame.fbp);
        Target &c = target(false, x.frame.fbp, x.frame.fbw, warna, tinggi); m_segar = std::min(tinggi, c.lukis); segarkan(c, m_segar); k.c = &c;      // gunting game sering 2048: baris di bawahnya dimuat di tembak() bila betul digambari
        if (p.adaZ) { Target &z = target(true, x.zbuf.zbp, x.frame.fbw, x.zbuf.psm, c.h); k.z = &z; if (!ztulis && zt == 1) p.adaZ = 0; }
        const uint32_t zp = x.zbuf.psm; m_zmaks = 1.0f; m_zk = zp == GS_PSM_Z32 ? 1.0f / 4294967296.0f : zp == GS_PSM_Z24 ? 1.0f / 16777216.0f : 1.0f / 65536.0f;
        // DATE
        if ((test >> 14 & 1) && !f24) { p.date = test >> 15 & 1 ? 2 : 1; salin(c); k.date = c.salin.view; k.nDate = c.salin.nomor; }
        // tekstur
        k.tex = m_putih.view; k.nTex = m_putih.nomor; k.amin = 0; k.amax = 255;
        if (pr.tme) {
            p.tme = 1; p.tfx = x.tex0.tfx & 3; p.tcc = k.adaA = x.tex0.tcc; const uint64_t cl = x.clamp; const int tw = m_st.textureWidth, th = m_st.textureHeight;
            const int wu = cl & 3, wv = cl >> 2 & 3, u0 = cl >> 4 & 1023, u1 = cl >> 14 & 1023, v0 = cl >> 24 & 1023, v1 = cl >> 34 & 1023;
            const int w = wu < 2 ? tw : wu == 2 ? std::max(u0, u1) + 1 : (u0 | u1) + 1, h = wv < 2 ? th : wv == 2 ? std::max(v0, v1) + 1 : (v0 | v1) + 1;
            const Sumber s = cariTekstur(w, h, &c); k.tex = s.view; k.nTex = s.nomor; k.amin = s.amin; k.amax = s.amax; p.rt = s.rt;
            p.lilitU = wu == 2 ? 1 : wu == 3 ? 2 : s.repU ? 0 : wu == 0 ? 3 : 4; p.lilitV = wv == 2 ? 1 : wv == 3 ? 2 : s.repV ? 0 : wv == 0 ? 3 : 4;
            k.d.uv[0] = 1.0f / s.w; k.d.uv[1] = 1.0f / s.h; k.d.uv[2] = s.gx; k.d.uv[3] = s.gy;
            if (p.lilitU) { k.d.wil[0] = wu >= 2 ? u0 : 0; k.d.wil[1] = wu >= 2 ? u1 : tw - 1; } if (p.lilitV) { k.d.wil[2] = wv >= 2 ? v0 : 0; k.d.wil[3] = wv >= 2 ? v1 : th - 1; }
            m_linear = m_st.linearFilter; k.sampler = m_linear | (p.lilitU == 0 && wu == 0) << 1 | (p.lilitV == 0 && wv == 0) << 2; k.d.uji[3] = m_st.texa.ta0;
            if (pr.fst) { m_tw = m_th = 1.0f / 16.0f; } else { m_tw = tw; m_th = th; }
        }
        k.d.layar[0] = 2.0f / c.w; k.d.layar[1] = 2.0f / c.h; const float g = p.spr ? 0.0f : 0.5f / S; k.d.layar[2] = -1.0f + g * k.d.layar[0]; k.d.layar[3] = -1.0f + g * k.d.layar[1];
        m_gunting = {x.scissor.x0, x.scissor.y0, std::min<int>(x.scissor.x1, c.w - 1), std::min<int>(x.scissor.y1, c.h - 1)};
        if (m_gunting.kosong()) { m_st = asli; return; }
        k.sc = {{m_gunting.x0 * S, m_gunting.y0 * S}, {uint32_t(m_gunting.x1 - m_gunting.x0 + 1) * S, uint32_t(m_gunting.y1 - m_gunting.y0 + 1) * S}};
        m_ox = x.xyoffset.ofx / 16.0f; m_oy = x.xyoffset.ofy / 16.0f;
        if (!m_ada || std::memcmp(&k, &m_k, sizeof k)) { tembak(); m_k = k; m_ada = true; }
        m_lewat = false; m_st = asli;
    }

    // ---- vertex ----
    Kepingan m_vb{}, m_ib{}; uint32_t m_vAwal = 0, m_vPakai = 0, m_iAwal = 0, m_iPakai = 0; uint32_t m_strip[2]{};
    static constexpr uint32_t VBYTE = 1u << 20, IBYTE = 256u << 10;
    uint32_t langkah() const { return m_k.p.spr ? sizeof(TitikSprite) : sizeof(Titik); }
    bool tempat(uint32_t nv, uint32_t ni)
    {
        if (m_vb.p && m_vPakai + (m_nV + nv) * langkah() <= VBYTE && m_iPakai + (m_nI + ni) * 2 <= IBYTE && m_nV + nv < 65535) return true;
        tembak(); if (!m_vb.p || m_vPakai + 256 > VBYTE) { m_vb = ambil(VBYTE, 48); m_vPakai = 0; } if (!m_ib.p || m_iPakai + 256 > IBYTE) { m_ib = ambil(IBYTE); m_iPakai = 0; }
        return false;
    }
    Titik *titik(uint32_t i) { return reinterpret_cast<Titik *>(m_vb.p + m_vPakai + i * langkah()); }
    void isi(Titik &d, const GSVertex &v, const GSVertex &w)
    {
        d.x = v.x - m_ox; d.y = v.y - m_oy; d.z = std::min(float(v.z) * m_zk, m_zmaks);
        if (m_st.prim.fst) { d.s = v.u * m_tw; d.t = v.v * m_th; d.q = 1.0f; } else { d.s = v.s * m_tw; d.t = v.t * m_th; d.q = v.q; }
        d.warna = w.r | uint32_t(w.g) << 8 | uint32_t(w.b) << 16 | uint32_t(w.a) << 24; d.lain = v.fog;
        m_vaMin = std::min(m_vaMin, w.a); m_vaMax = std::max(m_vaMax, w.a);
    }
    void prim(const GSVertex *v, int n, GSPrimType t, bool sambung)
    {
        if (m_siapkan) siapkan();
        if (m_lewat) return;
        ++H.prim;
#ifdef GSVK_UJI_LAMBAT
        static const char *hd = std::getenv("GSVK_HUD");
        if (hd && uint64_t(std::atoll(hd)) == H.frame && m_st.context.frame.fbw == 10 && v[0].z >= m_zDepan) {
            std::fprintf(stderr, "[hud] t%d n%d s%d tme%d tbp %x psm %x abe%d", int(t), n, int(sambung), int(m_st.prim.tme), m_st.context.tex0.tbp0, m_st.context.tex0.psm, int(m_st.prim.abe));
            for (int i = 0; i < n; ++i) std::fprintf(stderr, " | %.0f,%.0f", v[i].x - m_ox, v[i].y - m_oy);
            std::fprintf(stderr, "\n");
        }
#endif
        if (m_lebar && m_st.context.frame.fbw == 10) {
            float a = v[0].x, b = a, c = v[0].y, d = c; for (int i = 1; i < n; ++i) { a = std::min(a, v[i].x); b = std::max(b, v[i].x); c = std::min(c, v[i].y); d = std::max(d, v[i].y); }
            int np = 0; const GsvkProfil::Potong *p = m_r.profil->susun({a - m_ox, c - m_oy, b - m_ox, d - m_oy, float(v[0].z), v[0].z >= m_zDepan && v[n - 1].z >= m_zDepan, m_k.p.tme != 0, m_k.p.rt != 0, t == GS_PRIM_SPRITE}, np);
            if (np) return susun(v, n, t, sambung, p, np, a - m_ox, b - m_ox);
            if (m_petaAkhir) { m_petaAkhir = nullptr; sambung = false; }
        }
        bentuk(v, n, t, sambung);
    }
    // Potong primitif pada batas tiap potongan lalu pindahkan. Strip hanya disambung bila segitiga sebelumnya memakai pemetaan yang sama.
    void susun(const GSVertex *v, int n, GSPrimType t, bool sambung, const GsvkProfil::Potong *p, int np, float x0, float x1)
    {
        const auto kena = [&](const GsvkProfil::Potong &q) { return x1 > q.a && x0 < q.b; };
        const auto petakan = [&](const GsvkProfil::Potong &q, GSVertex &e) { e.x = m_ox + q.A + (e.x - m_ox - q.a) * ((q.B - q.A) / (q.b - q.a)); };
        int k = 0, satu = -1; for (int i = 0; i < np; ++i) if (kena(p[i])) { ++k; satu = i; }
        const bool garisTitik = n < 3 && t != GS_PRIM_SPRITE;
        if (k == 1 && (garisTitik || (x0 >= p[satu].a && x1 <= p[satu].b))) {
            GSVertex w[3]; for (int i = 0; i < n; ++i) { w[i] = v[i]; petakan(p[satu], w[i]); }
            if (m_petaAkhir != p + satu) { m_petaAkhir = p + satu; sambung = false; } return bentuk(w, n, t, sambung);
        }
        static const GsvkProfil::Potong terpotong{}; m_petaAkhir = &terpotong;
        if (garisTitik) { for (int i = 0; i < np; ++i) if (kena(p[i]) || (x0 == x1 && x0 >= p[i].a && x0 <= p[i].b)) { GSVertex w[2] = {v[0], v[n - 1]}; for (GSVertex &e : w) petakan(p[i], e); return bentuk(w, n, t, false); } return; }
        const auto antara = [](const GSVertex &a, const GSVertex &b, float x) {
            const float f = (x - a.x) / (b.x - a.x); GSVertex r = a; const auto c = [f](auto p, auto q) { return float(p) + (float(q) - float(p)) * f; };
            r.x = x; r.y = c(a.y, b.y); r.s = c(a.s, b.s); r.t = c(a.t, b.t); r.q = c(a.q, b.q); r.u = decltype(r.u)(c(a.u, b.u)); r.v = decltype(r.v)(c(a.v, b.v));
            r.r = uint8_t(c(a.r, b.r) + .5f); r.g = uint8_t(c(a.g, b.g) + .5f); r.b = uint8_t(c(a.b, b.b) + .5f); r.a = uint8_t(c(a.a, b.a) + .5f); return r;
        };
        for (int z = 0; z < np; ++z) {
            if (!kena(p[z])) continue;
            const float kiri = m_ox + p[z].a, kanan = m_ox + p[z].b;
            if (t == GS_PRIM_SPRITE) {                                             // mendatar dan tegak terpisah: hanya x dan s/u yang dipotong
                GSVertex w[2] = {v[0], v[1]};
                for (int i = 0; i < 2; ++i) if (w[i].x < kiri || w[i].x > kanan) { const GSVertex e = antara(v[0], v[1], w[i].x < kiri ? kiri : kanan); w[i].x = e.x; w[i].s = e.s; w[i].u = e.u; }
                for (GSVertex &e : w) petakan(p[z], e); bentuk(w, 2, t, false); continue;
            }
            GSVertex g[2][8]; int m = 3, s = 0; for (int i = 0; i < 3; ++i) g[0][i] = v[i];
            for (int sisi = 0; sisi < 2 && m; ++sisi) {
                const float x = sisi ? kanan : kiri; const auto dalam = [&](const GSVertex &e) { return sisi ? e.x <= x : e.x >= x; };
                int j = 0; for (int i = 0; i < m; ++i) { const GSVertex &a = g[s][i], &b = g[s][(i + 1) % m]; if (dalam(a)) g[s ^ 1][j++] = a; if (dalam(a) != dalam(b)) g[s ^ 1][j++] = antara(a, b, x); }
                m = j; s ^= 1;
            }
            for (int i = 0; i < m; ++i) petakan(p[z], g[s][i]);
            for (int i = 2; i < m; ++i) { const GSVertex w[3] = {g[s][0], g[s][i - 1], g[s][i]}; bentuk(w, 3, GS_PRIM_TRIANGLE, false); }
        }
    }
    void bentuk(const GSVertex *v, int n, GSPrimType t, bool sambung)
    {
        if (t == GS_PRIM_SPRITE) return sprite(v[0], v[1]);
        if (n < 3) return garis(v, n);
        float x0 = std::min({v[0].x, v[1].x, v[2].x}) - m_ox, x1 = std::max({v[0].x, v[1].x, v[2].x}) - m_ox, y0 = std::min({v[0].y, v[1].y, v[2].y}) - m_oy, y1 = std::max({v[0].y, v[1].y, v[2].y}) - m_oy;
        const bool terlihat = x1 >= m_gunting.x0 && x0 <= m_gunting.x1 + 1 && y1 >= m_gunting.y0 && y0 <= m_gunting.y1 + 1;
        const bool halus = m_st.prim.iip;
        if (!tempat(3, 3)) sambung = false;
        uint16_t *ix = reinterpret_cast<uint16_t *>(m_ib.p + m_iPakai) + m_nI;
        if (sambung && halus && m_strip[1] != ~0u) {                             // sambungan strip: dua titik sudah ada
            isi(*titik(m_nV), v[2], v[2]); const uint32_t a = m_strip[0], b = m_strip[1]; m_strip[0] = b; m_strip[1] = m_nV++;
            if (!terlihat) return;
            ix[0] = a; ix[1] = b; ix[2] = m_strip[1];
        } else {
            if (!terlihat && t != GS_PRIM_TRISTRIP) return;
            for (int i = 0; i < 3; ++i) isi(*titik(m_nV + i), v[i], halus ? v[i] : v[2]);
            if (terlihat) { ix[0] = m_nV; ix[1] = m_nV + 1; ix[2] = m_nV + 2; }
            m_strip[0] = m_nV + 1; m_strip[1] = m_nV + 2; m_nV += 3; if (!terlihat) return;
        }
        m_nI += 3; m_kena.gabung({int(x0), int(y0), int(x1) + 1, int(y1) + 1});
    }
    // Jalur utama geometri 3D: strip mentah langsung menjadi vertex GPU, tiap titik dihitung dan ditulis tepat sekali. Hasil sama
    // dengan prim() per segitiga: kotak kena, rentang alfa, dan pembuangan segitiga di luar gunting mengikuti rumus yang sama.
    bool strip(const GSStripMentah &r)
    {
        if (m_siapkan) siapkan();
        if (m_lewat) return true;
        if (!m_st.prim.iip || m_st.prim.fst || r.n > 4096) return false;
        if (m_lebar && m_st.context.frame.fbw == 10) {
            if (!m_r.profil->tigaDimensiUtuh()) return false;
            for (uint32_t i = 0; i < r.nSisa; ++i) if (r.sisa[i].z >= m_zDepan) return false;
            for (uint32_t i = 0; i < r.n; ++i) { uint32_t z; std::memcpy(&z, r.data + i * 48 + 40, 4); if ((r.kabut ? z >> 4 & 0xFFFFFF : z) >= uint32_t(m_zDepan)) return false; }
            m_petaAkhir = nullptr;
        }
        const uint32_t N = r.nSisa + r.n;
        if (!tempat(N, N * 3)) {
            if (m_vPakai + N * sizeof(Titik) > VBYTE) { m_vb = ambil(VBYTE, 48); m_vPakai = 0; }
            if (m_iPakai + N * 6 > IBYTE) { m_ib = ambil(IBYTE); m_iPakai = 0; }
        }
        Titik *d = titik(m_nV); uint16_t *ix = reinterpret_cast<uint16_t *>(m_ib.p + m_iPakai) + m_nI; uint16_t *const ix0 = ix; uint32_t no = m_nV;
        const __m128 tanda = _mm_castsi128_ps(_mm_setr_epi32(0, 0, int(0x80000000u), int(0x80000000u)));
        // kotak disimpan sebagai {x, y, -x, -y} supaya satu maksimum memberi keempat sisinya
        const __m128 batas = _mm_setr_ps(float(m_gunting.x0), float(m_gunting.y0), -float(m_gunting.x1 + 1), -float(m_gunting.y1 + 1));
        __m128 kena = _mm_set1_ps(-1e30f), P0 = kena, P1 = kena; uint32_t a0 = 0, a1 = 0, lo = m_vaMin, hi = m_vaMax, ada = 0;
        for (uint32_t i = 0; i < r.nSisa; ++i, ++d, ++no) {
            const GSVertex &v = r.sisa[i]; Titik t; t.x = v.x - m_ox; t.y = v.y - m_oy; t.z = std::min(float(v.z) * m_zk, m_zmaks); t.s = v.s * m_tw; t.t = v.t * m_th; t.q = v.q;
            t.warna = v.r | uint32_t(v.g) << 8 | uint32_t(v.b) << 16 | uint32_t(v.a) << 24; t.lain = v.fog; *d = t;
            P0 = P1; P1 = _mm_xor_ps(_mm_setr_ps(t.x, t.y, t.x, t.y), tanda); a0 = a1; a1 = v.a;
        }
        const __m128 geser = _mm_setr_ps(m_ox, m_oy, m_ox, m_oy), per16 = _mm_set1_ps(1.0f / 16.0f), kali = _mm_setr_ps(m_tw, m_th, 1.0f, 1.0f), satu = _mm_set1_ps(1.0f);
        const __m128i m16 = _mm_set1_epi32(0xFFFF), bait = _mm_setr_epi8(0, 4, 8, 12, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1);
        const uint8_t *p = r.data; const bool kb = r.kabut; const uint32_t tetap = r.kabutTetap;
        for (uint32_t i = 0; i < r.n; ++i, p += 48, ++d, ++no) {
            __m128 st = _mm_loadu_ps(reinterpret_cast<const float *>(p)); const __m128i w4 = _mm_loadu_si128(reinterpret_cast<const __m128i *>(p + 16)), ps = _mm_loadu_si128(reinterpret_cast<const __m128i *>(p + 32));
            uint64_t h; std::memcpy(&h, p + 40, 8);
            const __m128 xy = _mm_sub_ps(_mm_mul_ps(_mm_cvtepi32_ps(_mm_and_si128(_mm_shuffle_epi32(ps, 0x44), m16)), per16), geser);       // {x, y, x, y}
            const float z = std::min((kb ? float(int32_t(h >> 4 & 0xFFFFFF)) : float(uint32_t(h))) * m_zk, m_zmaks);
            st = _mm_mul_ps(st, kali); { const __m128 nol = _mm_cmpeq_ps(st, _mm_setzero_ps()); const __m128 g = _mm_or_ps(_mm_and_ps(nol, satu), _mm_andnot_ps(nol, st)); st = _mm_shuffle_ps(st, g, 0xE4); }      // Q nol dianggap 1
            const __m128 zs = _mm_unpacklo_ps(_mm_set_ss(z), st);                                                                          // {z, s, 0, t}
            const __m128i cf = _mm_unpacklo_epi32(_mm_shuffle_epi8(w4, bait), _mm_cvtsi32_si128(int(kb ? uint32_t(h >> 36 & 255) : tetap)));
            _mm_storeu_ps(&d->x, _mm_movelh_ps(xy, zs));
            _mm_storeu_ps(&d->t, _mm_movelh_ps(_mm_shuffle_ps(st, st, 0xE9), _mm_castsi128_ps(cf)));                                       // {t, q, warna, kabut}
            const __m128 P2 = _mm_xor_ps(xy, tanda); const uint32_t a2 = p[28];
            if (!(h >> 47 & 1) && r.nSisa + i >= 2) {
                ++ada; lo = std::min(lo, std::min(a0, std::min(a1, a2))); hi = std::max(hi, std::max(a0, std::max(a1, a2)));
                const __m128 k = _mm_max_ps(_mm_max_ps(P0, P1), P2);
                if (_mm_movemask_ps(_mm_cmpge_ps(k, batas)) == 15) { ix[0] = uint16_t(no - 2); ix[1] = uint16_t(no - 1); ix[2] = uint16_t(no); ix += 3; kena = _mm_max_ps(kena, k); }
            }
            P0 = P1; P1 = P2; a0 = a1; a1 = a2;
        }
        m_nV = no; H.prim += ada; m_vaMin = uint8_t(lo); m_vaMax = uint8_t(hi); m_strip[0] = m_strip[1] = ~0u;
        if (ix != ix0) { m_nI += uint32_t(ix - ix0); float k[4]; _mm_storeu_ps(k, kena); m_kena.gabung({int(-k[2]), int(-k[3]), int(k[0]) + 1, int(k[1]) + 1}); }
        return true;
    }
    // Titik dengan w asli: shader vertex mengembalikan w ke GPU, jadi pemotongan dan perspektif dikerjakan di sana.
    void klip(const uint8_t *data, uint32_t n, uint32_t ni)
    {
        if (m_siapkan) siapkan();
        if (m_lewat || !ni) return;
        m_petaAkhir = nullptr;
        if (!tempat(n, ni)) {
            if (m_vPakai + n * sizeof(Titik) > VBYTE) { m_vb = ambil(VBYTE, 48); m_vPakai = 0; }
            if (m_iPakai + ni * 2 > IBYTE) { m_ib = ambil(IBYTE); m_iPakai = 0; }
        }
        float k[4]; std::memcpy(k, data, 16); const uint8_t *p = data + 16; Titik *d = titik(m_nV); uint32_t lo = m_vaMin, hi = m_vaMax;
        const __m128 geser = _mm_setr_ps(m_ox, m_oy, 0, 0), kz = _mm_setr_ps(1, 1, m_zk, 1);
        for (uint32_t i = 0; i < n; ++i, p += 32, ++d) {
            const __m128 v = _mm_loadu_ps(reinterpret_cast<const float *>(p)), w = _mm_shuffle_ps(v, v, 0xFF);
            _mm_storeu_ps(&d->x, _mm_mul_ps(_mm_sub_ps(v, _mm_mul_ps(geser, w)), kz));        // {x, y, z, (w)}
            float f[2]; std::memcpy(f, p + 16, 8); uint32_t c[2]; std::memcpy(c, p + 24, 8);
            d->q = _mm_cvtss_f32(w); d->s = f[0] * m_tw; d->t = f[1] * m_th; d->warna = c[0]; d->lain = (c[1] & 255) | 0xFF00u;
            lo = std::min(lo, c[0] >> 24); hi = std::max(hi, c[0] >> 24);
        }
        uint16_t *ix = reinterpret_cast<uint16_t *>(m_ib.p + m_iPakai) + m_nI; const uint16_t dasar = uint16_t(m_nV);
        for (uint32_t i = 0; i < ni; ++i) { uint16_t x; std::memcpy(&x, p + i * 2, 2); ix[i] = uint16_t(x + dasar); }
        m_nV += n; m_nI += ni; H.prim += ni / 3; m_vaMin = uint8_t(lo); m_vaMax = uint8_t(hi); m_strip[0] = m_strip[1] = ~0u;
        auto j = [](float x) { return int(std::clamp(x, -8192.0f, 8192.0f)); };
        m_kena.gabung({j(k[0] - m_ox) - 1, j(k[1] - m_oy) - 1, j(k[2] - m_ox) + 1, j(k[3] - m_oy) + 1});
    }
    void sprite(const GSVertex &a, const GSVertex &b)
    {
        float x0 = a.x - m_ox, y0 = a.y - m_oy, x1 = b.x - m_ox, y1 = b.y - m_oy, u0 = 0, v0 = 0, u1 = 0, v1 = 0;
        if (m_k.p.tme) {
            if (m_st.prim.fst) { u0 = a.u * m_tw; v0 = a.v * m_th; u1 = b.u * m_tw; v1 = b.v * m_th; }
            else { const float q0 = a.q != 0 ? 1 / a.q : 1, q1 = b.q != 0 ? 1 / b.q : 1; u0 = a.s * q0 * m_tw; v0 = a.t * q0 * m_th; u1 = b.s * q1 * m_tw; v1 = b.t * q1 * m_th; }
        }
        if (x0 > x1) { std::swap(x0, x1); std::swap(u0, u1); } if (y0 > y1) { std::swap(y0, y1); std::swap(v0, v1); }
        const int X0 = int(std::ceil(x0)), X1 = int(std::ceil(x1)), Y0 = int(std::ceil(y0)), Y1 = int(std::ceil(y1));      // GS: piksel x dengan x0 <= x < x1
        if (X1 <= X0 || Y1 <= Y0 || X1 <= m_gunting.x0 || X0 > m_gunting.x1 || Y1 <= m_gunting.y0 || Y0 > m_gunting.y1) return;
        tempat(4, 6); TitikSprite *d = static_cast<TitikSprite *>(titik(m_nV)); GSVertex w = b; w.x = w.y = 0; w.u = w.v = 0; isi(d[0], w, b);
        // Texel yang diambil PS2 di piksel pertama dan terakhir menentukan pemetaan dan batas klem, jadi tepi tidak menarik texel tetangga pada 2x.
        auto sumbu = [&](float p0, float p1, float t0, float t1, int P0, int P1, float &e0, float &e1, float &k0, float &k1) {
            const float du = (t1 - t0) / (p1 - p0), a0 = t0 + (P0 - p0) * du, a1 = t0 + (P1 - 1 - p0) * du;
            if (m_linear) { e0 = a0 - 0.5f * du; k0 = std::min(a0, a1); k1 = std::max(a0, a1); if (m_k.p.rt) { const float l = std::min(std::fabs(du), 1.0f) * (0.5f - 0.5f / S); k0 -= l; k1 += l; } }
            else { e0 = std::fabs(std::fabs(du) - 1.0f) < 0.02f ? std::floor(a0) + 0.5f - 0.5f * du : a0 - 0.5f / S * du; k0 = std::floor(std::min(a0, a1)) + (m_k.p.rt ? 0.01f : 0.5f); k1 = std::floor(std::max(a0, a1)) + (m_k.p.rt ? 0.99f : 0.5f); }
            e1 = e0 + (P1 - P0) * du;
        };
        float eu0 = 0, eu1 = 0, ev0 = 0, ev1 = 0, k[4]{};
        if (m_k.p.tme) { sumbu(x0, x1, u0, u1, X0, X1, eu0, eu1, k[0], k[2]); sumbu(y0, y1, v0, v1, Y0, Y1, ev0, ev1, k[1], k[3]); }
        std::memcpy(d[0].k, k, 16); d[3] = d[2] = d[1] = d[0];
        for (int i = 0; i < 4; ++i) { d[i].x = i & 1 ? X1 : X0; d[i].y = i & 2 ? Y1 : Y0; d[i].s = i & 1 ? eu1 : eu0; d[i].t = i & 2 ? ev1 : ev0; d[i].q = 1.0f; }
        uint16_t *ix = reinterpret_cast<uint16_t *>(m_ib.p + m_iPakai) + m_nI; const uint16_t q[6] = {0, 1, 2, 2, 1, 3}; for (int i = 0; i < 6; ++i) ix[i] = uint16_t(m_nV + q[i]);
        m_nV += 4; m_nI += 6; m_kena.gabung({X0, Y0, X1 - 1, Y1 - 1});
    }
    void garis(const GSVertex *v, int n)                                          // titik dan garis setebal satu piksel PS2
    {
        const GSVertex &a = v[0], &b = v[n - 1]; const float dx = b.x - a.x, dy = b.y - a.y; const bool datar = std::fabs(dx) >= std::fabs(dy);
        tempat(4, 6); Titik *d = titik(m_nV); const GSVertex &wa = m_st.prim.iip ? a : b;
        isi(d[0], a, wa); d[1] = d[0]; isi(d[2], b, b); d[3] = d[2]; const float h = 0.5f;
        if (n == 1) { d[0].x -= h; d[0].y -= h; d[1].x -= h; d[1].y += h; d[2].x += h; d[2].y -= h; d[3].x += h; d[3].y += h; }
        else if (datar) { d[0].y -= h; d[1].y += h; d[2].y -= h; d[3].y += h; } else { d[0].x -= h; d[1].x += h; d[2].x -= h; d[3].x += h; }
        uint16_t *ix = reinterpret_cast<uint16_t *>(m_ib.p + m_iPakai) + m_nI; const uint16_t q[6] = {0, 1, 2, 2, 1, 3}; for (int i = 0; i < 6; ++i) ix[i] = uint16_t(m_nV + q[i]);
        m_nV += 4; m_nI += 6; m_kena.gabung({int(std::min(a.x, b.x) - m_ox) - 1, int(std::min(a.y, b.y) - m_oy) - 1, int(std::max(a.x, b.x) - m_ox) + 1, int(std::max(a.y, b.y) - m_oy) + 1});
    }

    // ---- kepemilikan halaman ----
    void milikkan(Target &t, Kotak k)
    {
        t.lukis = std::max(t.lukis, std::min(k.y1 + 1, t.h));
        k.x0 = std::max(k.x0, 0); k.y0 = std::max(k.y0, 0); k.x1 = std::min(k.x1, t.w - 1); k.y1 = std::min(k.y1, t.h - 1); if (k.kosong()) return;
        tiapHalaman(t.psm, blokDasar(t), t.fbw, k.x0, k.y0, k.x1, k.y1, [&](uint32_t p) { m_milik[p] = &t; m_sama[p] = false; const uint32_t i = (p - t.fbp) % HALAMAN; if (i < t.gen.size()) t.gen[i] = m_gen[p]; });
    }
    void tandai()
    {
        if (!m_nI || m_kena.kosong()) return;
        Kotak k{std::max(m_kena.x0, m_gunting0().x0), std::max(m_kena.y0, m_gunting0().y0), std::min(m_kena.x1, m_gunting0().x1), std::min(m_kena.y1, m_gunting0().y1)};
        if (k.kosong()) return;
        if (m_k.z && m_k.zmau) milikkan(*m_k.z, k);
        if (m_k.p.mask) milikkan(*m_k.c, k);
    }
    Kotak m_gunting0() const { const int x = m_k.sc.offset.x / S, y = m_k.sc.offset.y / S; return {x, y, x + int(m_k.sc.extent.width) / S - 1, y + int(m_k.sc.extent.height) / S - 1}; }

    // ---- gambar ----
    int m_segar = 0;                                                                    // isi target kini sudah terbaru sampai baris ini
    Target *m_pc = nullptr, *m_pz = nullptr; bool m_dalam = false; VkPipeline m_pipaKini = VK_NULL_HANDLE; VkDescriptorSet m_setKini = VK_NULL_HANDLE; float m_fixKini = -1; Dorong m_dorongKini{}; bool m_dorongAda = false;
    void akhiriPass() { tembak(); if (m_dalam) { vkCmdEndRenderPass_(cmdUtama()); m_dalam = false; } m_pc = m_pz = nullptr; }
    void tembak()
    {
        if (!m_nI) { m_nV = 0; m_kena = KOSONG; m_strip[0] = m_strip[1] = ~0u; return; }
        if (const int bawah = std::min({m_kena.y1, m_gunting0().y1, m_k.c->h - 1}) + 1; bawah > m_segar && !m_kena.kosong()) {
            m_segar = bawah; const uint32_t i = m_nI, v = m_nV; const Kotak k = m_kena; m_nI = 0; segarkan(*m_k.c, bawah); m_nI = i; m_nV = v; m_kena = k;
        }
        tandai(); const uint32_t nI = m_nI, l = langkah(), vo = m_vPakai, io = m_iPakai; m_vPakai += m_nV * l; m_vPakai = (m_vPakai + 47) / 48 * 48; m_iPakai += nI * 2; m_iPakai = (m_iPakai + 15) & ~15u;
        m_nI = m_nV = 0; m_kena = KOSONG; m_strip[0] = m_strip[1] = ~0u;
        // rentang alfa kumpulan ini: bila pasti lulus, discard tidak perlu dan GPU bisa menolak piksel lebih awal
        Kerja k = m_k; int lo = m_vaMin, hi = m_vaMax; m_vaMin = 255; m_vaMax = 0;
        if (k.p.tme && k.adaA) { if (k.p.tfx == 0) { lo = lo * k.amin >> 7; hi = std::min(hi * k.amax >> 7, 255); } else if (k.p.tfx == 2) { lo = lo + k.amin; hi = std::min(hi + k.amax, 255); } else { lo = k.amin; hi = k.amax; } lo = std::min(lo, 255); }
        const int r = k.aref; enum { SEMUA, SEBAGIAN, TIDAK } hasil = SEBAGIAN; float a0 = 0, a1 = 1e9f, bal = 0;
        switch (k.atst) {
        case 0: hasil = TIDAK; break; case 1: hasil = SEMUA; break;
        case 2: a1 = r; if (hi < r) hasil = SEMUA; else if (lo >= r) hasil = TIDAK; break;
        case 3: a1 = r + 1; if (hi <= r) hasil = SEMUA; else if (lo > r) hasil = TIDAK; break;
        case 4: a0 = r; a1 = r + 1; if (lo == r && hi == r) hasil = SEMUA; else if (r < lo || r > hi) hasil = TIDAK; break;
        case 5: a0 = r; if (lo >= r) hasil = SEMUA; else if (hi < r) hasil = TIDAK; break;
        case 6: a0 = r + 1; if (lo > r) hasil = SEMUA; else if (hi <= r) hasil = TIDAK; break;
        case 7: a0 = r; a1 = r + 1; bal = 1; if (r < lo || r > hi) hasil = SEMUA; else if (lo == r && hi == r) hasil = TIDAK; break;
        }
        static const char *rinci = std::getenv("GSVK_RINCI");                 // nomor frame yang tiap kumpulannya dicatat
        if (rinci && H.frame == uint64_t(std::atoll(rinci)))
            catat("[rinci] %u seg c %x/%u z %x tme %d tfx %d tcc %d abe %d op %d sf %d df %d kali %d mask %x atst %d/%d/%d z%d%d rt %d spr %d fix %.2f a %d..%d ta %d..%d warna %08x st %.1f,%.1f pos %.1f,%.1f,%.5f tex %llu", nI / 3, k.c->fbp, k.c->fbw, k.z ? k.z->fbp : 0, k.p.tme, k.p.tfx, k.p.tcc, k.p.blend, k.p.op, k.p.sf, k.p.df, k.p.kali, k.p.mask, k.atst, k.aref, k.afail, k.p.ztst, k.zmau, k.p.rt, k.p.spr, k.d.kabut[3], lo, hi, k.amin, k.amax,
                reinterpret_cast<Titik *>(m_vb.p + vo)->warna, reinterpret_cast<Titik *>(m_vb.p + vo)->s, reinterpret_cast<Titik *>(m_vb.p + vo)->t, reinterpret_cast<Titik *>(m_vb.p + vo)->x, reinterpret_cast<Titik *>(m_vb.p + vo)->y, reinterpret_cast<Titik *>(m_vb.p + vo)->z, (unsigned long long)k.nTex);
        k.d.uji[0] = a0; k.d.uji[1] = a1; k.d.uji[2] = bal; k.p.ztulis = k.zmau;
        const VkBuffer vb = m_vb.buf, ib = m_ib.buf; const VkDeviceSize va = m_vb.awal + vo, ia = m_ib.awal + io;
        auto lukis = [&](Pipa p) { if (p.mask || p.ztulis) gambar(k, p, vb, va, ib, ia, nI); };
        auto gagal = [&](Pipa p, uint8_t ate) { p.ate = ate; if (k.afail == 1) p.ztulis = 0; else if (k.afail == 2) p.mask = 0; else { p.ztulis = 0; p.mask &= 7; } lukis(p); };
        if (hasil == SEMUA) lukis(k.p);
        else if (hasil == TIDAK) { if (k.afail) gagal(k.p, 0); }
        else if (k.afail == 1 && !k.zmau) lukis(k.p);                     // FB_ONLY tanpa tulis Z = selalu menulis
        else { Pipa p = k.p; p.ate = 1; lukis(p); if (k.afail && !(k.afail == 2 && !k.zmau)) gagal(k.p, 2); }
        if (k.p.mask) ++k.c->versi;
    }
    void gambar(const Kerja &k, const Pipa &p, VkBuffer vb, VkDeviceSize va, VkBuffer ib, VkDeviceSize ia, uint32_t nI)
    {
        VkCommandBuffer c = cmdUtama();
        if (!m_dalam || m_pc != k.c || (p.adaZ && m_pz != k.z)) {
            if (m_dalam) vkCmdEndRenderPass_(c);
            ++H.pass; m_dalam = true; m_pc = k.c; m_pz = p.adaZ ? k.z : nullptr; const int h = std::min(k.c->h, m_pz ? m_pz->h : k.c->h) * S, w = k.c->w * S;
            VkRenderPassBeginInfo b{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO}; b.renderPass = m_pass[m_pz != nullptr]; b.framebuffer = fb(*k.c, m_pz, w, h); b.renderArea.extent = {uint32_t(w), uint32_t(h)};
            vkCmdBeginRenderPass_(c, &b, VK_SUBPASS_CONTENTS_INLINE); const VkViewport v{0, 0, float(k.c->w * S), float(k.c->h * S), 0, 1}; vkCmdSetViewport_(c, 0, 1, &v);
            m_pipaKini = VK_NULL_HANDLE; m_setKini = VK_NULL_HANDLE; m_fixKini = -1; m_dorongAda = false;
        }
        const VkPipeline pi = pipa(p, m_pz != nullptr); if (!pi) return;
        if (pi != m_pipaKini) { vkCmdBindPipeline_(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pi); m_pipaKini = pi; }
        const VkDescriptorSet s = set(k); if (s != m_setKini) { vkCmdBindDescriptorSets_(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_tata, 0, 1, &s, 0, nullptr); m_setKini = s; }
        if (!m_dorongAda || std::memcmp(&m_dorongKini, &k.d, sizeof k.d)) { vkCmdPushConstants_(c, m_tata, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof k.d, &k.d); m_dorongKini = k.d; m_dorongAda = true; }
        if (m_fixKini != k.fix) { const float f[4] = {k.fix, k.fix, k.fix, k.fix}; vkCmdSetBlendConstants_(c, f); m_fixKini = k.fix; }
        vkCmdSetScissor_(c, 0, 1, &k.sc); vkCmdBindVertexBuffers_(c, 0, 1, &vb, &va); vkCmdBindIndexBuffer_(c, ib, ia, VK_INDEX_TYPE_UINT16); vkCmdDrawIndexed_(c, nI, 1, 0, 0, 0); ++H.gambar;
    }
    std::map<std::pair<uint64_t, uint64_t>, VkFramebuffer> m_fb;
    VkFramebuffer fb(Target &c, Target *z, int w, int h)
    {
        VkFramebuffer &f = m_fb[{c.g.nomor, z ? z->g.nomor : 0}]; if (f) return f;
        const VkImageView v[2] = {c.g.view, z ? z->g.view : VK_NULL_HANDLE}; VkFramebufferCreateInfo i{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        i.renderPass = m_pass[z != nullptr]; i.attachmentCount = z ? 2 : 1; i.pAttachments = v; i.width = w; i.height = h; i.layers = 1; VK_OK(vkCreateFramebuffer_(A.alat, &i, nullptr, &f)); return f;
    }
    void buangFb(uint64_t n) { for (auto i = m_fb.begin(); i != m_fb.end();) if (i->first.first == n || i->first.second == n) { Gambar g; gambarBuang(g, i->second); i = m_fb.erase(i); } else ++i; }

    // ---- objek tetap ----
    VkRenderPass m_pass[2]{}; VkDescriptorSetLayout m_tataSet; VkPipelineLayout m_tata; VkShaderModule m_vs, m_fs; VkPipelineCache m_cache; VkSampler m_sampler[8]; std::map<std::pair<Pipa, bool>, VkPipeline> m_pipa; size_t m_pipaTersimpan = 0;
    struct KSet { uint64_t t, d, s; bool operator==(const KSet &o) const { return t == o.t && d == o.d && s == o.s; } };
    struct HSet { size_t operator()(const KSet &k) const { return (k.t * 0x9E3779B97F4A7C15ull ^ k.d * 0xC2B2AE3D27D4EB4Full ^ k.s) >> 7; } };
    std::unordered_map<KSet, VkDescriptorSet, HSet> m_set; std::vector<std::pair<VkDescriptorPool, uint64_t>> m_kolamLama; VkDescriptorPool m_kolam = VK_NULL_HANDLE; uint32_t m_nSet = 0;
    VkDescriptorSet set(const Kerja &k)
    {
        const KSet q{k.nTex, k.nDate, k.sampler}; if (auto i = m_set.find(q); i != m_set.end()) return i->second;
        if (!m_kolam || m_nSet == 2048) {
            if (m_kolam) { m_kolamLama.push_back({m_kolam, detak}); m_set.clear(); m_kolam = VK_NULL_HANDLE; }
            for (size_t i = 0; i < m_kolamLama.size(); ++i) if (detak - m_kolamLama[i].second > SLOT) { m_kolam = m_kolamLama[i].first; m_kolamLama.erase(m_kolamLama.begin() + i); vkResetDescriptorPool_(A.alat, m_kolam, 0); break; }
            if (!m_kolam) { const VkDescriptorPoolSize z{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4096}; VkDescriptorPoolCreateInfo i{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO}; i.maxSets = 2048; i.poolSizeCount = 1; i.pPoolSizes = &z; VK_OK(vkCreateDescriptorPool_(A.alat, &i, nullptr, &m_kolam)); }
            m_nSet = 0;
        }
        ++m_nSet; VkDescriptorSet s; VkDescriptorSetAllocateInfo a{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, m_kolam, 1, &m_tataSet}; VK_OK(vkAllocateDescriptorSets_(A.alat, &a, &s));
        const VkDescriptorImageInfo im[2] = {{m_sampler[k.sampler], k.tex, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}, {m_sampler[0], k.date ? k.date : m_putih.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}; w.dstSet = s; w.descriptorCount = 2; w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w.pImageInfo = im; vkUpdateDescriptorSets_(A.alat, 1, &w, 0, nullptr);
        return m_set[q] = s;
    }
    VkPipeline pipa(const Pipa &p, bool z)
    {
        VkPipeline &o = m_pipa[{p, z}]; if (o) return o;
        const auto t0 = std::chrono::steady_clock::now(); int32_t nilai[13] = {p.tme, p.tfx, p.tcc, p.fge, p.ate, p.kali, p.lilitU, p.lilitV, p.spr, p.rt, p.ffix, p.fba, p.date}; VkSpecializationMapEntry me[13]; for (uint32_t i = 0; i < 13; ++i) me[i] = {i, i * 4, 4};
        const VkSpecializationInfo sp{13, me, sizeof nilai, nilai}; VkPipelineShaderStageCreateInfo st[2]{};
        for (int i = 0; i < 2; ++i) { st[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO; st[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT; st[i].module = i ? m_fs : m_vs; st[i].pName = "main"; st[i].pSpecializationInfo = &sp; }
        const VkVertexInputBindingDescription vb{0, uint32_t(p.spr ? sizeof(TitikSprite) : sizeof(Titik)), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription va[5] = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 24}, {3, 0, VK_FORMAT_R8G8B8A8_UNORM, 28}, {4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, p.spr ? 32u : 0u}};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO}; vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &vb; vi.vertexAttributeDescriptionCount = 5; vi.pVertexAttributeDescriptions = va;
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO}; ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO}; vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO}; rs.lineWidth = 1; rs.cullMode = VK_CULL_MODE_NONE;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO}; ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO}; ds.depthTestEnable = p.adaZ; ds.depthWriteEnable = p.adaZ && p.ztulis; ds.depthCompareOp = p.ztst == 2 ? VK_COMPARE_OP_GREATER_OR_EQUAL : p.ztst == 3 ? VK_COMPARE_OP_GREATER : VK_COMPARE_OP_ALWAYS;
        auto faktor = [](int f) { switch (f) { case 0: return VK_BLEND_FACTOR_ONE; case 4: return VK_BLEND_FACTOR_ZERO; case 11: return VK_BLEND_FACTOR_SRC_ALPHA; case 12: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            case 21: return VK_BLEND_FACTOR_DST_ALPHA; case 22: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA; case 31: return VK_BLEND_FACTOR_CONSTANT_ALPHA; case 32: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA; default: return VK_BLEND_FACTOR_ONE; } };
        VkPipelineColorBlendAttachmentState ba{}; ba.blendEnable = p.blend; ba.srcColorBlendFactor = faktor(p.sf); ba.dstColorBlendFactor = faktor(p.df); ba.colorBlendOp = p.op == 2 ? VK_BLEND_OP_REVERSE_SUBTRACT : p.op == 1 ? VK_BLEND_OP_SUBTRACT : VK_BLEND_OP_ADD;
        ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO; ba.alphaBlendOp = VK_BLEND_OP_ADD; ba.colorWriteMask = p.mask;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO}; cb.attachmentCount = 1; cb.pAttachments = &ba;
        const VkDynamicState dn[3] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS}; VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO}; dy.dynamicStateCount = 3; dy.pDynamicStates = dn;
        VkGraphicsPipelineCreateInfo g{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO}; g.stageCount = 2; g.pStages = st; g.pVertexInputState = &vi; g.pInputAssemblyState = &ia; g.pViewportState = &vp; g.pRasterizationState = &rs; g.pMultisampleState = &ms; g.pDepthStencilState = &ds; g.pColorBlendState = &cb; g.pDynamicState = &dy; g.layout = m_tata; g.renderPass = m_pass[z];
        VK_OK(vkCreateGraphicsPipelines_(A.alat, m_cache, 1, &g, nullptr, &o)); ++H.pipa;
        const double ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); if (ms_ > 30) catat("[gsvk] pipeline ke-%zu dibuat %.0f ms", m_pipa.size(), ms_);
        return o;
    }
    std::string berkas(const char *n) const { return std::string(m_r.folder ? m_r.folder : "") + "/" + n; }
    static std::vector<uint8_t> bacaBerkas(const std::string &n) { std::vector<uint8_t> v; if (FILE *f = std::fopen(n.c_str(), "rb")) { std::fseek(f, 0, SEEK_END); v.resize(size_t(std::max(std::ftell(f), 0l))); std::rewind(f); if (std::fread(v.data(), 1, v.size(), f) != v.size()) v.clear(); std::fclose(f); } return v; }
    static void tulisBerkas(const std::string &n, const void *p, size_t k) { const std::string t = n + ".baru"; if (FILE *f = std::fopen(t.c_str(), "wb")) { const bool ok = std::fwrite(p, 1, k, f) == k; std::fclose(f); if (ok) { std::remove(n.c_str()); std::rename(t.c_str(), n.c_str()); } } }
    static constexpr uint32_t VERSI_PIPA = 0x47535631;                             // naikkan bila arti medan Pipa berubah
    void simpanPipa()
    {
        if (!m_r.folder || m_pipa.size() == m_pipaTersimpan) return;
        size_t n = 0; vkGetPipelineCacheData_(A.alat, m_cache, &n, nullptr); std::vector<uint8_t> d(n); vkGetPipelineCacheData_(A.alat, m_cache, &n, d.data()); tulisBerkas(berkas("vk_cache.bin"), d.data(), n);
        d.resize(4); std::memcpy(d.data(), &VERSI_PIPA, 4); for (auto &[k, v] : m_pipa) { const uint8_t *q = reinterpret_cast<const uint8_t *>(&k.first); d.insert(d.end(), q, q + sizeof(Pipa)); d.push_back(k.second); }
        tulisBerkas(berkas("pipa.bin"), d.data(), d.size()); m_pipaTersimpan = m_pipa.size();
    }
    void siapAwal()
    {
        for (int z = 0; z < 2; ++z) {
            VkAttachmentDescription at[2]{}; at[0].format = VK_FORMAT_R8G8B8A8_UNORM; at[1].format = VK_FORMAT_D32_SFLOAT;
            for (auto &a : at) { a.samples = VK_SAMPLE_COUNT_1_BIT; a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; a.storeOp = VK_ATTACHMENT_STORE_OP_STORE; a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE; }
            at[0].initialLayout = at[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; at[1].initialLayout = at[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            const VkAttachmentReference c{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, d{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL}; VkSubpassDescription su{}; su.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS; su.colorAttachmentCount = 1; su.pColorAttachments = &c; su.pDepthStencilAttachment = z ? &d : nullptr;
            const VkPipelineStageFlags L = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, B = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
            const VkAccessFlags T = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, R = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
            const VkSubpassDependency dp[2] = {{VK_SUBPASS_EXTERNAL, 0, B | L, L, T | VK_ACCESS_TRANSFER_WRITE_BIT, T | R, 0}, {0, VK_SUBPASS_EXTERNAL, L, B | L, T, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | T | R, 0}};
            VkRenderPassCreateInfo i{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO}; i.attachmentCount = z ? 2 : 1; i.pAttachments = at; i.subpassCount = 1; i.pSubpasses = &su; i.dependencyCount = 2; i.pDependencies = dp; VK_OK(vkCreateRenderPass_(A.alat, &i, nullptr, &m_pass[z]));
        }
        VkDescriptorSetLayoutBinding b[2]{}; for (uint32_t i = 0; i < 2; ++i) b[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo si{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO}; si.bindingCount = 2; si.pBindings = b; VK_OK(vkCreateDescriptorSetLayout_(A.alat, &si, nullptr, &m_tataSet));
        const VkPushConstantRange pr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Dorong)}; VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; pl.setLayoutCount = 1; pl.pSetLayouts = &m_tataSet; pl.pushConstantRangeCount = 1; pl.pPushConstantRanges = &pr; VK_OK(vkCreatePipelineLayout_(A.alat, &pl, nullptr, &m_tata));
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO}; mi.codeSize = sizeof spv_gs_vert; mi.pCode = spv_gs_vert; VK_OK(vkCreateShaderModule_(A.alat, &mi, nullptr, &m_vs)); mi.codeSize = sizeof spv_gs_frag; mi.pCode = spv_gs_frag; VK_OK(vkCreateShaderModule_(A.alat, &mi, nullptr, &m_fs));
        for (int i = 0; i < 8; ++i) { VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO}; s.magFilter = s.minFilter = i & 1 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST; s.addressModeU = i & 2 ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; s.addressModeV = i & 4 ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; s.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; VK_OK(vkCreateSampler_(A.alat, &s, nullptr, &m_sampler[i])); }
        m_putih = gambarBaru(1, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT); tataLetak(cmdMuat(), m_putih, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        const VkClearColorValue w{{1, 1, 1, 1}}; const VkImageSubresourceRange rg{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}; vkCmdClearColorImage_(cmdMuat(), m_putih.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &w, 1, &rg); tataLetak(cmdMuat(), m_putih, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        std::vector<uint8_t> d; if (m_r.folder) d = bacaBerkas(berkas("vk_cache.bin")); VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO}; ci.initialDataSize = d.size(); ci.pInitialData = d.data();
        if (vkCreatePipelineCache_(A.alat, &ci, nullptr, &m_cache) != VK_SUCCESS) { ci.initialDataSize = 0; VK_OK(vkCreatePipelineCache_(A.alat, &ci, nullptr, &m_cache)); }
        if (m_r.folder) { d = bacaBerkas(berkas("pipa.bin")); uint32_t v = 0; if (d.size() >= 4) std::memcpy(&v, d.data(), 4); if (v == VERSI_PIPA) for (size_t i = 4; i + sizeof(Pipa) + 1 <= d.size(); i += sizeof(Pipa) + 1) { Pipa p; std::memcpy(&p, &d[i], sizeof p); pipa(p, d[i + sizeof p] != 0); } }
        m_pipaTersimpan = m_pipa.size(); catat("[gsvk] siap: skala %dx, %zu pipeline dari cache, profil %s", S, m_pipa.size(), m_r.profil ? m_r.profil->nama() : "umum");
    }

    // ---- hapus dan tampil ----
    void hapus(const GSContext &c, uint32_t w)
    {
        GSDrawState s{}; s.context = c; s.context.test = 0x30000; s.context.zbuf.zmask = true; s.prim.type = GS_PRIM_SPRITE; const GSDrawState lama = m_st; m_st = s; m_siapkan = true; GSVertex v[2]; const float ox = c.xyoffset.ofx / 16.0f, oy = c.xyoffset.ofy / 16.0f;
        v[0].x = c.scissor.x0 + ox; v[0].y = c.scissor.y0 + oy; v[1].x = c.scissor.x1 + 1 + ox; v[1].y = c.scissor.y1 + 1 + oy; v[1].r = w; v[1].g = w >> 8; v[1].b = w >> 16; v[1].a = w >> 24; prim(v, 2, GS_PRIM_SPRITE, false); m_st = lama; m_siapkan = true;
    }
    // Gambar untuk alat ukur: frame diperkecil GPU, disalin ke memori CPU, lalu diserahkan setelah GPU pasti selesai.
    struct Tampung { Gambar g; Kepingan k{}; int w = 0, h = 0, jenis = 0; uint64_t vsync = 0, sejak = 0; std::atomic<int> pakai{0}; } m_tampung[4];
    void potret(Target &t, int ox, int oy, int w, int h, uint64_t vsync)
    {
        for (Tampung &p : m_tampung) if (p.pakai.load(std::memory_order_acquire) == 1 && detak - p.sejak >= SLOT) { p.pakai = 2; m_r.ukur->gambar(p.jenis, p.vsync, p.k.p, p.w, p.h, &p.pakai); }
        int lw = 0, lh = 0; const int jenis = m_r.ukur->minta(vsync, lw, lh); if (!jenis || w < 1 || h < 1) return;
        Tampung *p = nullptr;                            // tiga untuk jenis 1 (beruntun), satu untuk jenis lain; dibuat saat pertama diperlukan
        for (Tampung &x : m_tampung) if ((&x == &m_tampung[3]) == (jenis != 1) && x.pakai.load(std::memory_order_acquire) == 0 && (!x.g || (x.w == lw && x.h == lh))) { p = &x; if (x.g) break; }
        if (!p) { m_r.ukur->dilewati(); return; }
        const VkCommandBuffer c = cmdUtama();
        if (!p->g) { p->w = lw; p->h = lh; p->g = gambarBaru(lw, lh, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT); p->k = bufferTetap(VkDeviceSize(lw) * lh * 4); }
        tataLetak(c, p->g, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL); tataLetak(c, t.g, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkImageBlit bl{}; bl.srcSubresource = bl.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; bl.srcOffsets[0] = {ox * S, oy * S, 0}; bl.srcOffsets[1] = {(ox + w) * S, (oy + h) * S, 1}; bl.dstOffsets[1] = {lw, lh, 1};
        vkCmdBlitImage_(c, t.g.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, p->g.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_LINEAR);
        tataLetak(c, t.g, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); tataLetak(c, p->g, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy r{}; r.bufferOffset = p->k.awal; r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; r.imageExtent = {uint32_t(lw), uint32_t(lh), 1};
        vkCmdCopyImageToBuffer_(c, p->g.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, p->k.buf, 1, &r);
        p->jenis = jenis; p->vsync = vsync; p->sejak = detak; p->pakai = 1;
    }
    void tampil(const GSPresentationRequest &q, bool lewat)
    {
        ++H.frame; m_lebar = m_r.profil && m_r.profil->lebar(q.vsyncTick);
        if (m_r.jalurKlip) m_r.jalurKlip(!m_lebar || m_r.profil->tigaDimensiUtuh());
        if (lewat) { tembak(); return; }
        static const int lapor = std::getenv("GSVK_LAPOR") ? std::atoi(std::getenv("GSVK_LAPOR")) : 0; static int ke = 0; if (lapor && ++ke % lapor == 0) { H.frame = lapor; laporan(); H = GsvkHitung{}; H.frame = 1; }
        const bool a = q.pmode & 1, b = q.pmode & 2; uint64_t df = a ? q.dispfb1 : q.dispfb2, ds = a ? q.display1 : q.display2; uint32_t fbw = df >> 9 & 63; Target *t = nullptr; int w = 640, h = 448, ox = 0, oy = 0;
        if (a && b && sekali("dua-crt")) catat("[gsvk] dua sirkuit: pmode %llx dispfb %llx/%llx display %llx/%llx", (unsigned long long)q.pmode, (unsigned long long)q.dispfb1, (unsigned long long)q.dispfb2, (unsigned long long)q.display1, (unsigned long long)q.display2);
        if ((a || b) && fbw) {
            w = std::min(int((ds >> 32 & 0xFFF) + 1) / int((ds >> 23 & 15) + 1), int(fbw * 64)); h = int(ds >> 44 & 0x7FF) + 1; ox = df >> 32 & 0x7FF; oy = df >> 43 & 0x7FF; if (w < 64 || h < 64) { w = 640; h = 448; }
            t = &target(false, df & 511, fbw, df >> 15 & 31, std::min(oy + h, 1024)); segarkan(*t, oy + h); if (sekali("tampil")) catat("[gsvk] layar pertama: fbp %x %dx%d geser %d,%d smode2 %llx", t->fbp, w, h, ox, oy, (unsigned long long)q.smode2);
        }
        akhiriPass();
        if (m_r.ukur) { m_r.ukur->frame(q.vsyncTick, H); if (t) potret(*t, ox, oy, std::min(w, t->w - ox), std::min(h, t->h - oy), q.vsyncTick); }
        kirim(false); m_vb = {}; m_ib = {};
        VkCommandBuffer c; VkImage im; VkExtent2D e; const auto w0 = std::chrono::steady_clock::now();
        if (m_r.layar && m_r.layar->mulai(c, im, e, q.vsyncTick)) {
            const VkClearColorValue hitam{}; const VkImageSubresourceRange rg{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}; vkCmdClearColorImage_(c, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &hitam, 1, &rg);
            if (t) {
                VkImageMemoryBarrier mb{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER}; mb.srcAccessMask = mb.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; mb.oldLayout = mb.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; mb.srcQueueFamilyIndex = mb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; mb.image = im; mb.subresourceRange = rg;
                vkCmdPipelineBarrier_(c, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &mb);
                tataLetak(c, t->g, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); const int ra = m_lebar ? 16 : 4, rb = m_lebar ? 9 : 3, dw = std::min(int(e.width), int(e.height) * ra / rb), dh = std::min(int(e.height), int(e.width) * rb / ra), dx = (int(e.width) - dw) / 2, dy = (int(e.height) - dh) / 2;
                VkImageBlit bl{}; bl.srcSubresource = bl.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; bl.srcOffsets[0] = {ox * S, oy * S, 0}; bl.srcOffsets[1] = {std::min(ox + w, t->w) * S, std::min(oy + h, t->h) * S, 1}; bl.dstOffsets[0] = {dx, dy, 0}; bl.dstOffsets[1] = {dx + dw, dy + dh, 1};
                vkCmdBlitImage_(c, t->g.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_LINEAR); tataLetak(c, t->g, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            }
            m_r.layar->selesai();
        }
        H.detikLayar += std::chrono::duration<double>(std::chrono::steady_clock::now() - w0).count();
        if (H.frame % 600 == 0) { simpanPipa(); laporan(); }
        if (H.frame % 120 == 0) buangTekstur();
    }
    void buangTekstur()
    {
        const uint64_t batas = m_byteTekstur > (256u << 20) ? 60 : 1200;
        for (auto i = m_tekstur.begin(); i != m_tekstur.end();) if (H.frame - i->second->pakai > batas) { m_byteTekstur -= size_t(i->second->g.w) * i->second->g.h * 4; gambarBuang(i->second->g); i = m_tekstur.erase(i); } else ++i;
    }
};
}
}
std::unique_ptr<GSRasterBackend> gsvk_buat(const GsvkAlat &a, const GsvkAturan &r) { return std::make_unique<gsvk::Perender>(a, r); }
