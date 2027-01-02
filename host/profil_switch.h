// Pencuplik profil: tiap thread dijeda sebentar dan alamat instruksinya dicatat; tiap 4 ms saat game lambat, tiap 16 ms saat lancar
// (yang perlu dicari adalah beban saat lambat). Hasilnya masuk zip alat ukur sebagai profil_NNN.bin; dibaca tools/baca_laporan.py.
// Isi: catatan 12 bait {u32 jenis, i32 pc, i32 lr}; alamat = jarak dari __libnx_exception_handler.
//   jenis 0..7 = thread; 100 = penanda tiap detik {vsync, milidetik}; 101 = nama thread {urutan, 4 huruf}
#pragma once
#include <switch.h>
extern std::atomic<uint64_t> g_kofVsync;
namespace cuplik {
struct Catat { u32 jenis; s32 a, b; };
constexpr size_t kMaks = 1u << 13;
inline Thread g_t; inline std::atomic<bool> g_jalan{false};
inline void utama(void *)
{
    std::vector<uint8_t> v; int ke = 0;
    auto kosong = [&] { v.clear(); v.reserve((kMaks + 32) * sizeof(Catat)); };
    auto tulis = [&] { char n[32]; std::snprintf(n, sizeof n, "profil_%03d.bin", ++ke); perekam::serah(n, std::move(v)); v = {}; kosong(); };
    auto isi = [&](Catat c) { const auto *p = reinterpret_cast<const uint8_t *>(&c); v.insert(v.end(), p, p + sizeof c); };       // tempat sudah dipesan: tidak memanggil malloc
    kosong(); int nama = 0; const s64 dasar = reinterpret_cast<s64>(&__libnx_exception_handler); const u64 awal = armGetSystemTick(); u64 detik = 0;
    static ThreadContext c;
    while (g_jalan && ke < 400) {
        svcSleepThread(perekam::lambat() ? 4000000 : 16000000);
        for (; nama < std::min(8, g_nUtas.load()); ++nama) { Catat x{101, nama, 0}; std::memcpy(&x.b, g_utas[nama].nama, std::min<size_t>(4, std::strlen(g_utas[nama].nama))); isi(x); }
        const u64 ms = armTicksToNs(armGetSystemTick() - awal) / 1000000;
        if (ms / 1000 != detik) { detik = ms / 1000; isi({100, s32(g_kofVsync.load(std::memory_order_relaxed)), s32(ms)}); }
        for (int i = 0; i < nama; ++i) {                      // selama dijeda: hanya svc, tanpa kunci atau malloc
            if (R_FAILED(svcSetThreadActivity(g_utas[i].h, ThreadActivity_Paused))) continue;
            const Result r = svcGetThreadContext3(&c, g_utas[i].h);
            svcSetThreadActivity(g_utas[i].h, ThreadActivity_Runnable);
            if (R_SUCCEEDED(r)) isi({u32(i), s32(s64(c.pc.x) - dasar), s32(s64(c.lr) - dasar)});
        }
        if (v.size() / sizeof(Catat) >= kMaks) tulis();
    }
    tulis();
}
inline void mulai()
{
    g_jalan = true;
    if (R_FAILED(__real_threadCreate(&g_t, utama, nullptr, nullptr, 0x8000, 0x2A, -2)) || R_FAILED(threadStart(&g_t))) g_jalan = false;
    std::printf("[perekam] pencuplik %s\n", g_jalan ? "jalan" : "gagal");
}
inline void selesai() { if (g_jalan.exchange(false)) { threadWaitForExit(&g_t); threadClose(&g_t); } }
}
