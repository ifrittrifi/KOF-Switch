// Perekam otomatis: tiap 4 ms tiap thread dijeda sebentar dan alamat instruksinya dicatat, lalu ditulis ke
// /switch/KOF-Switch/KOF-Switch.profil. Dibaca dengan tools/baca_profil_switch.py bersama .map.gz dari build yang SAMA.
// Isi: catatan 12 bait {u32 jenis, i32 pc, i32 lr}; alamat = jarak dari __libnx_exception_handler.
//   jenis 0..7 = thread; 100 = penanda tiap detik {vsync, milidetik}; 101 = nama thread {urutan, 4 huruf}
#pragma once
#include <switch.h>
extern std::atomic<uint64_t> g_kofVsync;
namespace perekam {
struct Catat { u32 jenis; s32 a, b; };
constexpr size_t kMaks = 1u << 16;
inline Catat *g_isi = nullptr; inline Thread g_t; inline std::atomic<bool> g_jalan{false};
inline void utama(void *)
{
    FILE *f = std::fopen("/switch/KOF-Switch/KOF-Switch.profil", "wb"); if (!f) return;
    std::fprintf(f, "KOFPROF1 %-22s", KOF_VERSI); size_t n = 0, total = 0; int nama = 0;
    const s64 dasar = reinterpret_cast<s64>(&__libnx_exception_handler); const u64 awal = armGetSystemTick(); u64 detik = 0;
    static ThreadContext c;
    while (g_jalan && total < (24u << 20) / sizeof(Catat)) {
        svcSleepThread(4000000);
        for (; nama < std::min(8, g_nUtas.load()); ++nama) { Catat x{101, nama, 0}; std::memcpy(&x.b, g_utas[nama].nama, std::min<size_t>(4, std::strlen(g_utas[nama].nama))); g_isi[n++] = x; }
        const u64 ms = armTicksToNs(armGetSystemTick() - awal) / 1000000;
        if (ms / 1000 != detik) { detik = ms / 1000; g_isi[n++] = {100, s32(g_kofVsync.load(std::memory_order_relaxed)), s32(ms)}; }
        for (int i = 0; i < nama; ++i) {                      // selama dijeda: hanya svc, tanpa kunci atau malloc
            if (R_FAILED(svcSetThreadActivity(g_utas[i].h, ThreadActivity_Paused))) continue;
            const Result r = svcGetThreadContext3(&c, g_utas[i].h);
            svcSetThreadActivity(g_utas[i].h, ThreadActivity_Runnable);
            if (R_SUCCEEDED(r)) g_isi[n++] = {u32(i), s32(s64(c.pc.x) - dasar), s32(s64(c.lr) - dasar)};
        }
        if (n > kMaks - 32) { std::fwrite(g_isi, sizeof(Catat), n, f); std::fflush(f); total += n; n = 0; }
    }
    std::fwrite(g_isi, sizeof(Catat), n, f); std::fclose(f);
}
inline void mulai()
{
    g_isi = static_cast<Catat *>(std::malloc(kMaks * sizeof(Catat))); if (!g_isi) return;
    g_jalan = true;
    if (R_FAILED(__real_threadCreate(&g_t, utama, nullptr, nullptr, 0x8000, 0x2A, -2)) || R_FAILED(threadStart(&g_t))) g_jalan = false;
    std::printf("[perekam] %s\n", g_jalan ? "jalan" : "gagal");
}
inline void selesai() { if (g_jalan.exchange(false)) { threadWaitForExit(&g_t); threadClose(&g_t); } }
}
