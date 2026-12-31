// Kait per vblank di thread game: cheat (config.ini) dan alat bantu simulasi. Dipanggil EeScheduler::completeVSync.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "kof_cheat.h"
#include "kof_panggil.h"
#include <atomic>
extern std::atomic<uint64_t> g_kofVsync;
std::atomic<uint64_t> g_kofLebarVsync{0};
std::atomic<bool> g_kofLayarLebar{false}, g_kofAdegan{false};      // adegan: latar 3D tanpa petarung (pembuka Story) dengan kamera yang sudah dilebarkan

// Awal RwCameraSetViewWindow (0x13B2F0), a1 -> {x, y}. Selama pertandingan sudut pandang 4:3 dilebarkan menjadi 16:9;
// tinggi pandang tetap, jadi model tidak berubah bentuk dan penyaringan objek di tepi ikut melebar.
void kofKaitKamera(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
{
    if (!kofOpsi().lebar) return;
    bool petarung = kofBaca<uint32_t>(rdram, 0x817D80) && kofBaca<uint32_t>(rdram, 0x817F40), adegan = false;
    if (GPR_U32(ctx, 31) == 0x1E5E28) {
        // Kamera baru dibuat. Pembuatnya terbaca dari alamat balik di tumpukan: 0x4C0000-0x4EFFFF = layar pertandingan dan Story, selain itu menu.
        const uint32_t sp = GPR_U32(ctx, 29);
        for (int i = 0; i < 96 && !adegan; ++i) { const uint32_t w = kofBaca<uint32_t>(rdram, sp + i * 4); adegan = w >= 0x4C0000 && w < 0x4F0000 && !(w & 3) && kofBaca<uint32_t>(rdram, w - 8) >> 26 == 3; }
        g_kofAdegan.store(adegan, std::memory_order_relaxed); if (!adegan) return;
    } else if (!petarung) return;
    const uint32_t a = GPR_U32(ctx, 5); const float x = kofBaca<float>(rdram, a), y = kofBaca<float>(rdram, a + 4);
    if (!(y > 0) || x / y < 1.32f || x / y > 1.35f) return;
    kofTulis<float>(rdram, a, x * (4.0f / 3.0f)); if (petarung) g_kofLebarVsync.store(g_kofVsync.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}
#ifndef SWITCH
void kofAwas(uint8_t *ram, uint64_t vsync);
#endif
bool kofTiapVblank(uint8_t *ram, uint64_t vsync)
{
    // Saat kilatan super kamera tidak diperbarui puluhan frame, jadi profil gsvk juga melihat HUD.
    uint32_t p1, p2; std::memcpy(&p1, ram + 0x817D80, 4); std::memcpy(&p2, ram + 0x817F40, 4);
    g_kofLayarLebar.store(kofOpsi().lebar, std::memory_order_relaxed);
    if (!p1 || !p2) g_kofLebarVsync.store(0, std::memory_order_relaxed);
#ifndef SWITCH
    kofAwas(ram, vsync);
    static const bool diam = std::getenv("KOF_DIAM") != nullptr;     // lawan berdiri diam: dianggap pemain 2 tanpa tombol
    if (diam) std::memset(ram + 0x8190D4, 0, 4);
    // KOF_RAM=dir:vsync,vsync : simpan RAM tamu pada vblank tertentu
    static const char *e = std::getenv("KOF_RAM"); static const char *p = e ? std::strchr(e, ':') + 1 : nullptr;
    if (p && *p && vsync >= std::strtoull(p, nullptr, 10)) {
        char n[512]; std::snprintf(n, sizeof n, "%.*s/ram_%llu.bin", int(std::strchr(e, ':') - e), e, std::strtoull(p, nullptr, 10));
        if (FILE *f = std::fopen(n, "wb")) { std::fwrite(ram, 1, 32u << 20, f); std::fclose(f); }
        p = std::strchr(p, ','); if (p) ++p;
    }
#endif
    // Catat pertandingan supaya kejadian di konsol bisa diulang persis di simulasi: arena dan tabel jurus kedua pemain.
    if (vsync % 30 == 0) {
        static uint32_t lama[3]; uint32_t kini[3] = {ram[0x81C690], 0, 0};
        for (int i = 0; i < 2; ++i) {
            uint32_t o; std::memcpy(&o, ram + 0x817D80 + i * 0x1C0, 4);
            if (o >= 0x100000 && o < 0x1FFFF00) std::memcpy(&kini[1 + i], ram + o + 0xC4, 4);
        }
        if (kini[1] && std::memcmp(lama, kini, sizeof kini)) {
            std::memcpy(lama, kini, sizeof kini);
            std::printf("[main] vsync %llu arena %u pemain %x lawan %x\n", (unsigned long long)vsync, kini[0], kini[1], kini[2]);
        }
    }
    kofCheat(ram, vsync);
#ifndef SWITCH
    static const bool ketat = std::getenv("KOF_KETAT") != nullptr;
    if (ketat) return false;
#endif
    return p1 && p2;
}
