// Cheat KOF 2006 (SLUS-21365). Semua diatur config.ini; alamat dan cara kerjanya dijelaskan di dekat pemakaiannya.
#include "kof_cheat.h"
#include "kof_panggil.h"
#include "raylib.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

void sub_0037F900_0x37f900(uint8_t *, R5900Context *, PS2Runtime *);

namespace {
struct Atur : KofOpsi {
    bool buka = true, r3 = true, l3 = true, chae = true;
    float darah = 5, stamina = 10, tahan = 20;   // persen dari maksimum per detik; 0 = mati
};
const char kBawaan[] =
    "; KOF-Switch\n"
    "[cheat]\n"
    "; semua karakter, warna, arena, musik, profil (true / false)\n"
    "unlock_all = true\n"
    "\n"
    "; Regen: persen dari nilai maksimum yang pulih tiap 1 detik.\n"
    "; Contoh 20 = pulih 20% dari maksimum per detik. Tulis false untuk mematikan.\n"
    "regen_health = 5\n"
    "; meteran tenaga, maksimum = 3 bintang\n"
    "regen_stamina = 10\n"
    "; meteran pertahanan (guard)\n"
    "regen_guard = 20\n"
    "\n"
    "; stik kanan ditekan = jurus bintang 3, stik kiri ditekan = jurus bintang 2 (true / false)\n"
    "r3_bintang3 = true\n"
    "l3_bintang2 = true\n"
    "; bintang 2 Chae Lim aslinya jurus balasan (baru menyerang bila dipukul). true = lewat L3 selalu menyerang\n"
    "l3_chae_selalu_serang = true\n"
    "\n"
    "[tampilan]\n"
    "; penghitung FPS di kiri atas\n"
    "fps = true\n"
    "; layar lebar 16:9 di semua layar (model, tulisan, dan ikon tidak ditarik)\n"
    "widescreen = true\n"
    "; alat ukur otomatis: KOF-Switch-laporan-1.zip dst.\n"
    "rekam = true\n"
    "; video dan potret ikut direkam ke dalam zip itu\n"
    "rekam_layar = true\n";

Atur baca()
{
    Atur a;
    std::string p = "config.ini";
#ifdef SWITCH
    p = "sdmc:/switch/KOF-Switch/config.ini";
#else
    if (const char *e = std::getenv("KOF_CONFIG")) p = e;
#endif
    FILE *f = std::fopen(p.c_str(), "r");
    if (!f) {
        if ((f = std::fopen(p.c_str(), "w"))) { std::fputs(kBawaan, f); std::fclose(f); }
        f = nullptr;
    }
    char b[256], k[64], v[64];
    while (f && std::fgets(b, sizeof b, f)) {
        if (std::sscanf(b, " %63[a-z0-9_] = %63[a-zA-Z0-9.]", k, v) != 2) continue;
        const std::string n = k; const char h = char(v[0] | 32);
        const bool nyala = h == 't' || std::atof(v) != 0;
        auto regen = [&](float &r) { if (h != 't') r = std::clamp(float(std::atof(v)), 0.0f, 6000.0f); };   // true = nilai bawaan
        if (n == "unlock_all") a.buka = nyala;
        else if (n == "regen_health") regen(a.darah);
        else if (n == "regen_stamina") regen(a.stamina);
        else if (n == "regen_guard") regen(a.tahan);
        else if (n == "r3_bintang3") a.r3 = nyala;
        else if (n == "l3_bintang2") a.l3 = nyala;
        else if (n == "fps") a.fps = nyala;
        else if (n == "widescreen") a.lebar = nyala;
        else if (n == "rekam") a.rekam = nyala;
        else if (n == "rekam_layar") a.rekamLayar = nyala;
        else if (n == "l3_chae_selalu_serang") a.chae = nyala;
    }
    if (f) std::fclose(f);
    std::printf("[cheat] unlock=%d health=%.1f%% stamina=%.1f%% guard=%.1f%% per detik, r3=%d l3=%d\n", a.buka, a.darah,
                a.stamina, a.tahan, a.r3, a.l3);
    return a;
}
const Atur &atur() { static const Atur a = baca(); return a; }

}
const KofOpsi &kofOpsi() { return atur(); }
namespace {
constexpr uint32_t kPemain = 0x817DC0, kLangkah = 0x1C0;    // darah +BC/+C0, tahan +C4/+C5, persen +C6, stok +C8/+C9
constexpr uint32_t kKomputer = 0x8190D0;                     // [i] != 0: pemain i digerakkan komputer
struct Minta { int sisa = 0; uint32_t bintang = 0; bool lama[2]{}, dibuka = false; int balas = 0, tunggu = 0; } g_minta[2];   // tombol pintas jurus per pemain
float g_sisaStok[2], g_sisaTahan[2];     // pecahan yang belum genap 1 satuan meteran

// Tabel karakter: 38 baris x 0x30 bait sesudah nama; bait 0 = terbuka, 1 = profil, sisanya warna.
void bukaSemua(uint8_t *m)
{
    if (std::memcmp(m + 0x81CF30, "KYO", 4)) return;         // tabel belum disusun game
    for (uint32_t i = 0, a = 0x81CF1C; i < 38; ++i, a += 0x30) {
        kofTulis<uint32_t>(m, a, 0x01010701);
        kofTulis<uint32_t>(m, a + 4, 0x01010101);
        kofTulis<uint32_t>(m, a + 12, 0x01010101);
    }
    // Penanda arena + uji suara. 0x81C690 sendiri = arena yang sedang dimuat: jangan disentuh (kode yang beredar
    // menimpanya dan membuat pemuatan arena macet).
    std::memset(m + 0x81C692, 1, 16);
}

// Jumlah stok yang diminta fungsi syarat jurus: cari "jal hasStock" dan argumen keduanya.
uint32_t stokDiminta(const uint8_t *m, uint32_t f)
{
    for (uint32_t i = 0; i < 60; ++i) {
        const uint32_t x = kofBaca<uint32_t>(m, f + i * 4);
        if (x == 0x03E00008u) return 0;
        if (x != (0x0C000000u | (0x3A6F70u >> 2))) continue;
        for (int k = int(i) + 1; k >= 0; --k) {
            const uint32_t y = kofBaca<uint32_t>(m, f + uint32_t(k) * 4);
            if ((y >> 16) == 0x2405u) return y & 0xFFFFu;
        }
        return 0;
    }
    return 0;
}

// Ada jurus yang tidak tercantum di pohon perintah: buat simpul sendiri di RAM kosong (0x7F000) dan panggil nomornya.
uint32_t simpulLangsung(uint8_t *m, uint32_t pemain, uint32_t j, uint32_t prioritas = 0x14)
{
    const uint32_t e = 0x7F000 + pemain * 16;
    kofTulis<uint32_t>(m, e, 0x00100000); kofTulis<uint32_t>(m, e + 4, 4);      // syarat 0x10: di darat; kelas 4: super
    kofTulis<uint32_t>(m, e + 8, ~0u); kofTulis<uint32_t>(m, e + 12, 0xFF000000u | prioritas << 8 | j);
    return e;
}

struct Cari {
    uint8_t *m; R5900Context *ctx; PS2Runtime *rt;
    uint32_t cmd, tabel, konteks, bintang;
    uint32_t dari = 0xFF;                  // kuda-kuda yang harus sedang berjalan (simpul +F = 80 + nomor)
    // Pohon perintah: u16 jumlah, lalu simpul 16 bait {tombol, syarat, kelas, .., +8 cabang, +C indeks jurus}.
    bool telusur(uint32_t pohon, int dalam)
    {
        const uint32_t n = kofBaca<uint16_t>(m, pohon);
        if (dalam > 12 || n > 256) return false;
        for (uint32_t i = 0, e = pohon + 4; i < n; ++i, e += 16) {
            const uint32_t j = m[(e + 12) & PS2_RAM_MASK];
            if (j == 0xFF) {
                const uint32_t o = kofBaca<uint32_t>(m, e + 8);
                if (o && o != ~0u && telusur(e + o, dalam + 1)) return true;
            } else if (j < 0x80 && stokDiminta(m, kofBaca<uint32_t>(m, tabel + j * 8 + 4)) == bintang) {
                if (boleh(e)) return true;
                const uint32_t b = m[(e + 15) & PS2_RAM_MASK];
                if (b >= 0x80 && b < 0xFF) dari = b - 0x80;
            }
        }
        return false;
    }
    // Tanya game sendiri (0x37F900): kelas gerakan, keadaan, dan syarat jurus. Bila boleh, simpul terpilih di cmd+48.
    bool boleh(uint32_t simpul)
    {
        const R5900Context simpan = *ctx; const int sisa = g_kofSisa;
        g_kofSisa = 1 << 24;                                  // jangan dijeda penjadwal di tengah kait
        SET_GPR_U32(ctx, 29, konteks - 0x40);
        SET_GPR_U32(ctx, 4, cmd); SET_GPR_U32(ctx, 5, konteks); SET_GPR_U32(ctx, 6, simpul);
        SET_GPR_U32(ctx, 31, 0x380600u);
        ctx->pc = 0x37F900u;
        sub_0037F900_0x37f900(m, ctx, rt);
        *ctx = simpan; g_kofSisa = sisa;
        return kofBaca<uint32_t>(m, cmd + 0x48) == simpul;
    }
};
}

// Awal 0x380600 (jalankan perintah pilihan pemain manusia, a0 = pelacak perintah).
void kofKaitPerintah(uint8_t *m, R5900Context *ctx, PS2Runtime *rt)
{
    if (!(g_minta[0].sisa | g_minta[1].sisa)) return;
    const uint32_t cmd = GPR_U32(ctx, 4), objek = kofBaca<uint32_t>(m, cmd + 0x14), i = m[(objek + 0x30) & PS2_RAM_MASK];
    if (i > 1 || !g_minta[i].sisa) return;
    const uint32_t bintang = g_minta[i].bintang;
    const uint32_t stok = (kPemain + i * kLangkah + 0xC8), lama = m[stok], pilihan = kofBaca<uint32_t>(m, cmd + 0x48);
    m[stok] = uint8_t(std::max(lama, bintang)); kofTulis<uint32_t>(m, cmd + 0x48, 0);
    const uint32_t konteks = (GPR_U32(ctx, 29) - 0x80) & ~15u;
    std::memset(m + (konteks & PS2_RAM_MASK), 0, 0x20);
    kofTulis<uint16_t>(m, konteks + 0xC, 0xD);
    Cari c{m, ctx, rt, cmd, kofBaca<uint32_t>(m, objek + 0xC4), konteks, bintang};
    bool jadi = c.telusur(kofBaca<uint32_t>(m, cmd + 0x1C), 0);
    if (!jadi && c.dari != 0xFF) {
        // Hanya sah dari sebuah kuda-kuda: jalankan jurus pembukanya, bintang 2/3 menyusul begitu game mengizinkan.
        // Chae Lim: kuda-kuda 4 dimasuki lewat Tidal Wave Whap (18), lalu Furious Feet of the Phoenix (24). Jurus itu
        // jurus balasan: ia menunggu +-1 detik dan rangkaian tendangannya baru keluar bila lawan memukul.
        const uint32_t b = c.tabel == 0x6E5710 && c.dari == 4 ? 18 : c.dari;
        if (!g_minta[i].dibuka && c.boleh(simpulLangsung(m, i, b, 1))) {
            std::printf("[cheat] bintang %u: pemain %u pembuka %u\n", bintang, i + 1, b);
            g_minta[i].dibuka = true; g_minta[i].sisa = 90; m[stok] = uint8_t(lama); return;
        }
    } else
    for (uint32_t j = 0; j < 40 && !jadi; ++j)
        jadi = stokDiminta(m, kofBaca<uint32_t>(m, c.tabel + j * 8 + 4)) == bintang && c.boleh(simpulLangsung(m, i, j));
    if (jadi) {
        std::printf("[cheat] bintang %u: pemain %u tabel %x jurus %u%s\n", bintang, i + 1, c.tabel, m[(kofBaca<uint32_t>(m, cmd + 0x48) + 12) & PS2_RAM_MASK],
                    kofBaca<uint32_t>(m, cmd + 0x48) < 0x80000 ? " (langsung)" : "");
        g_minta[i].sisa = 0; g_minta[i].balas = c.tabel == 0x6E5710 && bintang == 2 ? 120 : 0; g_minta[i].tunggu = 0; return;
    }
    if (g_minta[i].sisa == 1) {
        const uint32_t o = kofBaca<uint32_t>(m, kPemain + i * kLangkah - 0x40);
        std::printf("[cheat] bintang %u: pemain %u tabel %x belum bisa keluar (kelas %x keadaan %x tahap %x)\n", bintang, i + 1, c.tabel,
                    kofBaca<uint16_t>(m, o + 0xE8), kofBaca<uint32_t>(m, objek + 0x38), m[(objek + 0x4A) & PS2_RAM_MASK]);
    }
    m[stok] = uint8_t(lama); kofTulis<uint32_t>(m, cmd + 0x48, pilihan);
}

// Suara karakter selalu Jepang: nama "voice_u.afs" di data ELF diganti voice_j.afs sebelum game membaca apa pun (susunan
// 2070 isinya sama). Jangan dilakukan di vblank: di konsol berkasnya sudah dicari sebelum vblank pertama.
void kofSebelumMulai(uint8_t *m) { if (!std::memcmp(m + 0x77B168, "voice_u.afs", 11)) m[0x77B16E] = 'j'; }

void kofCheat(uint8_t *m, uint64_t vsync)
{
    const Atur &a = atur();
    if (a.buka && vsync % 30 == 0) bukaSemua(m);
    // VOICESTYLE di Sound Options (0 = Jepang, 1 = Inggris) ditahan di 0; berkasnya sendiri dialihkan di kofSebelumMulai.
    if (vsync > 600) m[0x785EFF] = 0;
    for (uint32_t i = 0; i < 2; ++i) {
        Minta &t = g_minta[i];
        if (t.sisa) --t.sisa;
        const bool kini[2] = {a.l3 && IsGamepadButtonDown(int(i), GAMEPAD_BUTTON_LEFT_THUMB),
                              a.r3 && IsGamepadButtonDown(int(i), GAMEPAD_BUTTON_RIGHT_THUMB)};
        for (uint32_t b = 0; b < 2; ++b) {                    // ingat 20 bingkai: keluar begitu keadaan mengizinkan
            if (kini[b] && !t.lama[b]) { t.sisa = 20; t.bintang = 2 + b; t.dibuka = false; }
            t.lama[b] = kini[b];
        }
        const uint32_t p = kPemain + i * kLangkah;
        if (t.balas && --t.balas && a.chae) {
            // Furious Feet of the Phoenix menunggu di 0x34DF90 sampai bit 0x10000 (kena pukul) menyala di +38.
            const uint32_t o = kofBaca<uint32_t>(m, p - 0x40);
            if (o && kofBaca<uint32_t>(m, o) == 0x34DF90u && ++t.tunggu >= 10) {
                kofTulis<uint32_t>(m, o + 0x38, kofBaca<uint32_t>(m, o + 0x38) | 0x10000u);
                t.balas = 0;
            }
        }
        const float penuh = kofBaca<float>(m, p + 0xC0); float d = kofBaca<float>(m, p + 0xBC);
        if (kofBaca<uint32_t>(m, kKomputer + i * 4) || penuh != 200.0f || !(d > 0)) continue;
        if (d < penuh) kofTulis<float>(m, p + 0xBC, std::min(penuh, d + penuh * a.darah / 6000));
        const uint32_t tMaks = m[p + 0xC5];
        if (m[p + 0xC4] < tMaks) {
            g_sisaTahan[i] += tMaks * a.tahan / 6000;
            const uint32_t n = uint32_t(g_sisaTahan[i]); g_sisaTahan[i] -= float(n);
            m[p + 0xC4] = uint8_t(std::min(tMaks, m[p + 0xC4] + n));
        } else g_sisaTahan[i] = 0;
        // tenaga: stok (0-3) dan persen (0-100) dihitung sebagai satu meteran 0-300
        const uint32_t per = m[p + 0xC7], tenaga = m[p + 0xC8] * per + m[p + 0xC6], maks = m[p + 0xC9] * per;
        if (!per || tenaga >= maks) { g_sisaStok[i] = 0; continue; }
        g_sisaStok[i] += maks * a.stamina / 6000;
        const uint32_t n = uint32_t(g_sisaStok[i]), t2 = std::min(maks, tenaga + n); g_sisaStok[i] -= float(n);
        m[p + 0xC8] = uint8_t(t2 / per); m[p + 0xC6] = uint8_t(t2 % per);
    }
}
