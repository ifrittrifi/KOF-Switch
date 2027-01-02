// Host Nintendo Switch: libnx (tombol, suara, thread) + layar: MesaBO2-Switch (NVK/Vulkan), atau deko3d bila KOF_DEKO3D.
// Keluar: tahan + dan - selama 1 detik. Log: sdmc:/switch/KOF-Switch/KOF-Switch.log
#include "raylib.h"
#include "analog.h"
#include "gsvk.h"
#include "ukur_kof.h"
#include "profil_kof.h"
#include "kof_cheat.h"
#include "ps2_runtime.h"
#ifdef KOF_DEKO3D
#include "gsdk.h"
#define LAYAR_FPS gsdk_fps
#else
#include <mesabo2/mesabo2.h>
#define LAYAR_FPS mesabo2_fps
#endif
#include <condition_variable>
#include <mutex>
#include <switch.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#ifndef KOF_VERSI
#define KOF_VERSI "lokal"
#endif

uint64_t spu2AudioPushedFrames(); uint64_t spu2AudioUnderruns(); uint64_t spu2AudioLatencyDroppedFrames();

namespace {
PadState g_pad;
std::atomic<unsigned> g_arah{0};       // analog kiri sebagai arah (analog.h)
bool g_ready = false, g_exit = false;
u64 g_hold = 0;

// ---- pengukur waktu CPU per thread, dicetak tiap 10 detik ----
struct Utas { const char *nama; Handle h; u64 lalu; } g_utas[8]; std::atomic<int> g_nUtas{0};
void utasMulai(const char *nama)
{
    // Inti yang disukai: 1 = kode game, 2 = VIF/VU1, 0 = GS + tampilan + penyalin rantai DMA + IOP/suara. Kernel boleh memindahkan bila inti lain kosong.
    const int inti = !std::strcmp(nama, "game") ? 1 : !std::strcmp(nama, "grafis") ? 2 : 0;
    const Handle h = threadGetCurHandle();
    const Result r = svcSetThreadCoreMask(h, inti, 7);
    // "salin" dan "iop" berbagi inti 0 dengan GS dan kerjanya singkat-singkat, tetapi ditunggu grafis/game: selalu didahulukan.
    if (!std::strcmp(nama, "perekam")) svcSetThreadPriority(h, 0x3B);            // hanya memakai waktu yang tersisa
    if (!std::strcmp(nama, "salin") || !std::strcmp(nama, "iop")) { s32 p = 0x2C; if (R_SUCCEEDED(svcGetThreadPriority(&p, h))) svcSetThreadPriority(h, u32(p - 1)); }
    const int n = g_nUtas.fetch_add(1);
    if (n < 8) { g_utas[n] = {nama, h, 0}; perekam::namaUtas(n, nama); }
    std::printf("[utas] %s inti %d (%x)\n", nama, inti, r);
}
// ---- alat ukur otomatis (perekam.h): /switch/KOF-Switch/KOF-Switch-laporan-N.zip ----
std::atomic<u64> g_tombol{0};
UkurKof g_ukur;
GsvkUkur *ukur()
{
    if (!kofOpsi().rekam) return nullptr;
    g_ukur.utas = [](double *ms) {
        for (int i = 0; i < std::min(8, g_nUtas.load()); ++i) { u64 t = 0; svcGetInfo(&t, InfoType_ThreadTickCount, g_utas[i].h, ~0ull); ms[i] = double(t) * 1e3 / double(armGetSystemTickFreq()); }
    };
    g_ukur.tombol = [] { return unsigned(g_tombol.load(std::memory_order_relaxed)); };
#ifdef KOF_DEKO3D
    g_ukur.detikGpu = gsdk_detikGpu;
#endif
    return &g_ukur;
}
std::vector<uint8_t> petaKode()                         // map.gz build ini ikut di dalam NRO (romfs)
{
    std::vector<uint8_t> v; const Result r = romfsInit();
    if (FILE *f = R_SUCCEEDED(r) ? std::fopen("romfs:/peta.gz", "rb") : nullptr) { uint8_t d[16384]; while (size_t n = std::fread(d, 1, sizeof d, f)) v.insert(v.end(), d, d + n); std::fclose(f); }
    std::printf("[perekam] peta kode %zu byte (%x)\n", v.size(), r); return v;
}
void mulaiRekam()
{
    perekam::Atur a; a.awalan = "/switch/KOF-Switch/KOF-Switch-laporan"; a.log = "/switch/KOF-Switch/KOF-Switch.log"; a.versi = "KOF-Switch " KOF_VERSI;
    a.layar = kofOpsi().rekamLayar; a.utas = utasMulai; a.peta = petaKode; perekam::mulai(a);
}
void laporUtas()
{
    static u64 lalu = 0; const u64 kini = armGetSystemTick();
    if (kini - lalu < 10 * armGetSystemTickFreq()) return;
    if (lalu) {
        std::printf("[utas]");
        for (int i = 0; i < std::min(8, g_nUtas.load()); ++i) {
            u64 t = 0; svcGetInfo(&t, InfoType_ThreadTickCount, g_utas[i].h, ~0ull);
            std::printf(" %s %.0f%%", g_utas[i].nama, 100.0 * double(t - g_utas[i].lalu) / double(kini - lalu)); g_utas[i].lalu = t;
        }
        static u64 dorong = 0, buang = 0, habis = 0;
        const u64 d = spu2AudioPushedFrames(), b = spu2AudioLatencyDroppedFrames(), u = spu2AudioUnderruns();
        // kecepatan suara = waktu game / waktu nyata: di bawah 100% berarti game lambat dan suara pasti terputus
        std::printf(" | layar %u fps | suara %.0f%% putus %llu buang %llu\n", LAYAR_FPS(), 100.0 * double(d - dorong) / 48000.0 * double(armGetSystemTickFreq()) / double(kini - lalu),
                    (unsigned long long)(u - habis), (unsigned long long)(b - buang));
        laporAsli(); dorong = d; buang = b; habis = u; std::fflush(stdout);
    }
    lalu = kini;
}

#ifdef KOF_DEKO3D
// ---- layar: gambar akhir gsvk disalin ke swapchain deko3d (3 gambar, FIFO) ----
std::unique_ptr<GSRasterBackend> buat()
{
    GsdkAtur k; k.jendela = nwindowGetDefault(); k.fps = kofOpsi().fps;
    // Resolusi internal selalu 2x (1280x896); ini hanya ukuran gambar yang dikirim ke layar, mengikuti dok/genggam.
    k.ukuran = [](uint32_t &w, uint32_t &h) { const bool dok = appletGetOperationMode() == AppletOperationMode_Console; w = dok ? 1920 : 1280; h = dok ? 1080 : 720; };
    GsvkAlat a; GsvkLayar *l = nullptr;
    if (!gsdk_mulai(k, a, l)) { std::printf("[layar] deko3d gagal\n"); std::fflush(stdout); return nullptr; }
    GsvkAturan r; r.skala = 2; r.layar = l; r.profil = kofProfil(); r.utas = utasMulai; r.jalurKlip = [](bool b) { g_asliBoleh.store(b, std::memory_order_relaxed); };      // folder kosong: cache Vulkan tidak disentuh
    r.ukur = ukur(); return gsvk_buat(a, r);
}
#else
// ---- layar: gambar akhir gsvk disalin ke swapchain MesaBO2 (FIFO) ----
MesaBo2Context g_vk; bool g_vkOk = false;
struct Layar : GsvkLayar {
    MesaBo2Frame f{};
    bool mulai(VkCommandBuffer &c, VkImage &g, VkExtent2D &l, uint64_t) override
    {
        if (mesabo2_begin_frame(&g_vk, &f)) return false;
        c = f.cmd; g = f.image; l = g_vk.extent; return true;
    }
    void selesai() override { mesabo2_end_frame(&g_vk, &f); }
} g_layar;
std::unique_ptr<GSRasterBackend> buat()
{
    MesaBo2Config k{}; k.app_name = "KOF-Switch"; k.vsync = 1; k.min_images = 3; k.fps_counter = kofOpsi().fps;
    // Resolusi internal selalu 2x (1280x896); ini hanya ukuran gambar yang dikirim ke layar.
    const bool dok = appletGetOperationMode() == AppletOperationMode_Console;
    k.width = dok ? 1920 : 1280; k.height = dok ? 1080 : 720;
    if (const int r = mesabo2_init(&k, &g_vk)) { std::printf("[layar] MesaBO2 gagal (%d)\n", r); std::fflush(stdout); return nullptr; }
    g_vkOk = true; std::printf("[layar] %s %ux%u\n", g_vk.gpu_name, g_vk.extent.width, g_vk.extent.height); std::fflush(stdout);
    GsvkAlat a{g_vk.instance, g_vk.physical_device, g_vk.device, g_vk.queue, g_vk.queue_family, g_vk.gipa, g_vk.gdpa};
    GsvkAturan r; r.skala = 2; r.layar = &g_layar; r.profil = kofProfil(); r.utas = utasMulai; r.jalurKlip = [](bool b) { g_asliBoleh.store(b, std::memory_order_relaxed); }; r.folder = "/switch/KOF-Switch";
    r.ukur = ukur(); return gsvk_buat(a, r);
}
#endif

AudioCallback g_cb = nullptr;
Thread g_audioThr; std::atomic<bool> g_audioRun{false}; bool g_audioOk = false;
constexpr u32 kFrames = 1024, kBufs = 4;
void audioMain(void *)
{
    const size_t sz = kFrames * 4, al = (sz + 0xFFF) & ~size_t(0xFFF);
    AudioOutBuffer b[kBufs]{};
    for (auto &x : b) {
        x.buffer = memalign(0x1000, al); x.buffer_size = al; x.data_size = sz;
        std::memset(x.buffer, 0, al); audoutAppendAudioOutBuffer(&x);
    }
    while (g_audioRun) {
        AudioOutBuffer *r = nullptr; u32 n = 0;
        if (R_FAILED(audoutWaitPlayFinish(&r, &n, 100000000ull)) || !r) continue;
        g_cb(r->buffer, kFrames); audoutAppendAudioOutBuffer(r);
    }
    audoutStopAudioOut();
    for (auto &x : b) std::free(x.buffer);
}
}

// std::thread di libnx hanya mendapat tumpukan 128 KB: beri 8 MB (fungsi game bersarang dalam).
extern "C" Result __real_threadCreate(Thread *, ThreadFunc, void *, void *, size_t, int, int);
extern "C" Result __wrap_threadCreate(Thread *t, ThreadFunc f, void *a, void *mem, size_t st, int prio, int core)
{
    if (core == -2) { st = std::max<size_t>(st, 8u << 20); core = 0; }     // inti sebenarnya diatur utasMulai()
    return __real_threadCreate(t, f, a, mem, st, prio, core);
}

u32 __nx_applet_type = AppletType_Application;   // memori aplikasi penuh

extern "C" void __libnx_exception_handler(ThreadExceptionDump *);
u64 g_ramTamu = 0;                       // awal RAM tamu, untuk laporan jatuh
#include "profil_switch.h"

extern std::unique_ptr<GSRasterBackend> (*g_buatPerender)();
extern void (*g_utasMulai)(const char *);

int main(int, char **)
{
    const char *elf = "/switch/KOF-Switch/disc/SLUS_213.65";
    g_buatPerender = buat; g_utasMulai = utasMulai;
    int hasil = 1;
    try {
        if (FILE *f = std::fopen(elf, "rb")) std::fclose(f);
        else std::printf("[mulai] berkas game tidak ada: %s (salin isi disc ke folder itu)\n", elf);
        std::fflush(stdout);
        static PS2Runtime rt;
        if (!rt.initialize("KOF-Switch")) std::printf("[mulai] runtime gagal\n");
        else if (!rt.loadELF(elf)) std::printf("[mulai] ELF gagal dimuat\n");
        else { g_ramTamu = reinterpret_cast<u64>(rt.memory().getRDRAM()); if (kofOpsi().rekam) { mulaiRekam(); cuplik::mulai(); } rt.run(); hasil = 0; }
    } catch (const std::exception &e) { std::printf("[mulai] exception: %s\n", e.what()); }
    catch (...) { std::printf("[mulai] exception tak dikenal\n"); }
    cuplik::selesai(); perekam::selesai(); std::fflush(stdout); fsdevCommitDevice("sdmc");
    std::_Exit(hasil);
}

extern "C" void userAppInit()
{
    mkdir("sdmc:/switch", 0777); mkdir("sdmc:/switch/KOF-Switch", 0777);
    std::freopen("sdmc:/switch/KOF-Switch/KOF-Switch.log", "w", stdout);
    static char buf[1 << 16];
    std::setvbuf(stdout, buf, _IOFBF, sizeof buf);       // jangan menulis ke SD tiap baris
    dup2(fileno(stdout), fileno(stderr));
    std::printf("KOF-Switch %s\n", KOF_VERSI); std::fflush(stdout);
}

// Penulis pc/lr/rantai panggilan bila jatuh; pc dicatat sebagai jarak dari __libnx_exception_handler.
extern "C" { alignas(16) u8 __nx_exception_stack[0x8000]; u64 __nx_exception_stack_size = sizeof __nx_exception_stack; }
extern "C" void __libnx_exception_handler(ThreadExceptionDump *c)
{
    const u64 base = reinterpret_cast<u64>(&__libnx_exception_handler);
    // esr = jenis kesalahan (izin/terjemahan/perataan); ram = jarak alamat dari awal RAM tamu 32 MB
    std::printf("[crash] sebab=%x esr=%x ram%+ld alamat=%lx pc=dasar%+ld lr=dasar%+ld\n", c->error_desc, c->esr, long(c->far.x - g_ramTamu), c->far.x,
                long(c->pc.x - base), long(c->lr.x - base));
    u64 fp = c->fp.x;
    for (int i = 0; i < 16 && fp && !(fp & 7); ++i) {
        const u64 *p = reinterpret_cast<const u64 *>(fp);
        std::printf("[crash]  #%d dasar%+ld\n", i, long(p[1] - base)); fp = p[0];
    }
    std::fflush(stdout); fsdevCommitDevice("sdmc");
}

void SetConfigFlags(unsigned) {}
void SetTargetFPS(int) {}
void InitWindow(int, int, const char *)
{
    padConfigureInput(2, HidNpadStyleSet_NpadStandard); padInitializeDefault(&g_pad);
    g_ready = true;
}
void CloseWindow() { g_ready = false; }
bool IsWindowReady() { return g_ready; }
bool WindowShouldClose() { return g_exit || !appletMainLoop(); }
int GetScreenWidth() { return 1280; }
int GetScreenHeight() { return 720; }
void BeginDrawing()
{
    padUpdate(&g_pad);
    static bool aktif = false; const HidAnalogStickState st = padGetStickPos(&g_pad, 0);
    const unsigned arah = arah8(st.x / float(JOYSTICK_MAX), st.y / float(JOYSTICK_MAX), aktif);
    const bool silang = padGetButtons(&g_pad) & (HidNpadButton_Up | HidNpadButton_Down | HidNpadButton_Left | HidNpadButton_Right);
    g_arah.store(silang ? 0u : arah, std::memory_order_relaxed);         // tombol arah menang atas analog
    g_tombol.store(padGetButtons(&g_pad), std::memory_order_relaxed);
    const u64 k = padGetButtons(&g_pad), both = HidNpadButton_Plus | HidNpadButton_Minus;
    if ((k & both) != both) g_hold = 0;
    else if (!g_hold) g_hold = armGetSystemTick();
    else if (armTicksToNs(armGetSystemTick() - g_hold) > 1000000000ull) g_exit = true;
    laporUtas();
}
void ClearBackground(Color) {}
void DrawTexturePro(Texture2D, Rectangle, Rectangle, Vector2, float, Color) {}
void EndDrawing()                                       // layar digambar thread GS; di sini hanya baca tombol 60x sedetik
{
    static u64 lalu = 0; const u64 kini = armGetSystemTick(), satu = armGetSystemTickFreq() / 60;
    if (kini - lalu < satu) svcSleepThread(armTicksToNs(satu - (kini - lalu)));
    lalu = armGetSystemTick();
}
Image GenImageColor(int w, int h, Color c)
{
    auto *p = static_cast<u32 *>(std::malloc(size_t(w) * h * 4));
    u32 v; std::memcpy(&v, &c, 4); std::fill_n(p, size_t(w) * h, v); return {p, w, h, 1, 7};
}
void UnloadImage(Image i) { std::free(i.data); }
Texture2D LoadTextureFromImage(Image i) { return {1, i.width, i.height, 1, 7}; }
void UpdateTexture(Texture2D, const void *) {}
void UnloadTexture(Texture2D) {}

bool IsKeyDown(int) { return false; }
bool IsGamepadAvailable(int pad) { return pad == 0; }
bool IsGamepadButtonDown(int pad, int b)
{
    if (pad) return false;
    u64 m = 0; unsigned a = 0;
    switch (b) {   // menurut letak tombol: B Switch = silang PS2
    case GAMEPAD_BUTTON_LEFT_FACE_UP: m = HidNpadButton_Up; a = ARAH_ATAS; break;
    case GAMEPAD_BUTTON_LEFT_FACE_RIGHT: m = HidNpadButton_Right; a = ARAH_KANAN; break;
    case GAMEPAD_BUTTON_LEFT_FACE_DOWN: m = HidNpadButton_Down; a = ARAH_BAWAH; break;
    case GAMEPAD_BUTTON_LEFT_FACE_LEFT: m = HidNpadButton_Left; a = ARAH_KIRI; break;
    case GAMEPAD_BUTTON_RIGHT_FACE_UP: m = HidNpadButton_X; break;
    case GAMEPAD_BUTTON_RIGHT_FACE_RIGHT: m = HidNpadButton_A; break;
    case GAMEPAD_BUTTON_RIGHT_FACE_DOWN: m = HidNpadButton_B; break;
    case GAMEPAD_BUTTON_RIGHT_FACE_LEFT: m = HidNpadButton_Y; break;
    case GAMEPAD_BUTTON_LEFT_TRIGGER_1: m = HidNpadButton_L; break;
    case GAMEPAD_BUTTON_RIGHT_TRIGGER_1: m = HidNpadButton_R; break;
    case GAMEPAD_BUTTON_LEFT_TRIGGER_2: m = HidNpadButton_ZL; break;
    case GAMEPAD_BUTTON_RIGHT_TRIGGER_2: m = HidNpadButton_ZR; break;
    case GAMEPAD_BUTTON_MIDDLE_LEFT: m = HidNpadButton_Minus; break;
    case GAMEPAD_BUTTON_MIDDLE_RIGHT: m = HidNpadButton_Plus; break;
    case GAMEPAD_BUTTON_LEFT_THUMB: m = HidNpadButton_StickL; break;
    case GAMEPAD_BUTTON_RIGHT_THUMB: m = HidNpadButton_StickR; break;
    default: break;
    }
    return (padGetButtons(&g_pad) & m) != 0 || (g_arah.load(std::memory_order_relaxed) & a) != 0;
}
float GetGamepadAxisMovement(int pad, int axis)
{
    if (pad) return 0;
    const HidAnalogStickState l = padGetStickPos(&g_pad, 0), r = padGetStickPos(&g_pad, 1);
    float v = 0;
    switch (axis) {
    case GAMEPAD_AXIS_LEFT_X: v = l.x; break;
    case GAMEPAD_AXIS_LEFT_Y: v = -l.y; break;
    case GAMEPAD_AXIS_RIGHT_X: v = r.x; break;
    case GAMEPAD_AXIS_RIGHT_Y: v = -r.y; break;
    default: return 0;
    }
    return std::clamp(v / float(JOYSTICK_MAX), -1.0f, 1.0f);
}

void InitAudioDevice() { g_audioOk = R_SUCCEEDED(audoutInitialize()) && R_SUCCEEDED(audoutStartAudioOut()); }
void CloseAudioDevice() { if (g_audioOk) audoutExit(); g_audioOk = false; }
bool IsAudioDeviceReady() { return g_audioOk; }
AudioStream LoadAudioStream(unsigned r, unsigned s, unsigned c) { return {&g_audioThr, nullptr, r, s, c}; }
bool IsAudioStreamValid(AudioStream s) { return s.buffer != nullptr; }
void SetAudioStreamCallback(AudioStream, AudioCallback cb) { g_cb = cb; }
void PlayAudioStream(AudioStream)
{
    if (!g_cb || g_audioRun.exchange(true)) return;
    if (R_FAILED(__real_threadCreate(&g_audioThr, audioMain, nullptr, nullptr, 0x10000, 0x2B, 0)) ||
        R_FAILED(threadStart(&g_audioThr))) g_audioRun = false;
}
void StopAudioStream(AudioStream)
{
    if (g_audioRun.exchange(false)) { threadWaitForExit(&g_audioThr); threadClose(&g_audioThr); }
}
void UnloadAudioStream(AudioStream s) { StopAudioStream(s); }
