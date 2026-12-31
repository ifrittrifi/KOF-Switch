// Host Nintendo Switch (libnx). GS masih digambar CPU, jadi gambar akhir cukup disalin ke framebuffer
// libnx dan diperbesar oleh pengolah layar; tidak perlu Vulkan sampai GS pindah ke GPU.
// Keluar: tahan + dan - selama 1 detik. Log: sdmc:/switch/KOF-Switch/KOF-Switch.log
#include "raylib.h"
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

namespace {
constexpr u32 kFbW = 856, kFbH = 512;    // 640 piksel PS2 (4:3) di tengah bidang 16:9 selebar 853
Framebuffer g_fb;
u32 *g_out = nullptr; u32 g_stride = 0;
PadState g_pad;
bool g_ready = false, g_exit = false;
u64 g_hold = 0;
struct { int w = 0, h = 0; std::vector<u32> px; } g_tex;
std::atomic<int> g_threads{0};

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

// std::thread di libnx hanya mendapat tumpukan 128 KB dan inti bawaan. Beri tumpukan 8 MB dan sebar:
// inti 0 tampilan + suara, inti 1 thread game (dibuat pertama), inti 2 thread GS.
extern "C" Result __real_threadCreate(Thread *, ThreadFunc, void *, void *, size_t, int, int);
extern "C" Result __wrap_threadCreate(Thread *t, ThreadFunc f, void *a, void *mem, size_t st, int prio, int core)
{
    if (core == -2) {
        st = std::max<size_t>(st, 8u << 20);
        const int n = g_threads.fetch_add(1);
        core = 1 + (n & 1);
    }
    return __real_threadCreate(t, f, a, mem, st, prio, core);
}

extern "C" void userAppInit()
{
    mkdir("sdmc:/switch", 0777); mkdir("sdmc:/switch/KOF-Switch", 0777);
    std::freopen("sdmc:/switch/KOF-Switch/KOF-Switch.log", "w", stdout);
    static char buf[1 << 16];
    std::setvbuf(stdout, buf, _IOFBF, sizeof buf);       // jangan menulis ke SD tiap baris
    dup2(fileno(stdout), fileno(stderr));
    setenv("PS2X_GS_THREADS", "1", 0);
    std::printf("KOF-Switch %s\n", KOF_VERSI); std::fflush(stdout);
}

// Penulis pc/lr/rantai panggilan bila jatuh; pc dicatat sebagai jarak dari __libnx_exception_handler.
extern "C" { alignas(16) u8 __nx_exception_stack[0x8000]; u64 __nx_exception_stack_size = sizeof __nx_exception_stack; }
extern "C" void __libnx_exception_handler(ThreadExceptionDump *c)
{
    const u64 base = reinterpret_cast<u64>(&__libnx_exception_handler);
    std::printf("[crash] sebab=%x alamat=%lx pc=dasar%+ld lr=dasar%+ld\n", c->error_desc, c->far.x,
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
    framebufferCreate(&g_fb, nwindowGetDefault(), kFbW, kFbH, PIXEL_FORMAT_RGBA_8888, 3);
    framebufferMakeLinear(&g_fb);
    g_ready = true;
}
void CloseWindow() { if (g_ready) framebufferClose(&g_fb); g_ready = false; }
bool IsWindowReady() { return g_ready; }
bool WindowShouldClose() { return g_exit || !appletMainLoop(); }
int GetScreenWidth() { return kFbW; }
int GetScreenHeight() { return kFbH; }
void BeginDrawing()
{
    padUpdate(&g_pad);
    const u64 k = padGetButtons(&g_pad), both = HidNpadButton_Plus | HidNpadButton_Minus;
    if ((k & both) != both) g_hold = 0;
    else if (!g_hold) g_hold = armGetSystemTick();
    else if (armTicksToNs(armGetSystemTick() - g_hold) > 1000000000ull) g_exit = true;
    u32 st; g_out = static_cast<u32 *>(framebufferBegin(&g_fb, &st)); g_stride = st / 4;
}
void ClearBackground(Color) { if (g_out) std::memset(g_out, 0, size_t(g_stride) * 4 * kFbH); }
void DrawTexturePro(Texture2D, Rectangle s, Rectangle, Vector2, float, Color)
{
    if (!g_out) return;
    const u32 w = std::min<u32>(u32(s.width), g_tex.w), h = std::min<u32>({u32(s.height), u32(g_tex.h), kFbH});
    // Lebar: regangkan w -> 640; tinggi: bidang dipotong setinggi h, layar yang memperbesar.
    for (u32 y = 0; y < h; ++y) {
        const u32 *in = g_tex.px.data() + size_t(y) * g_tex.w; u32 *o = g_out + size_t(y) * g_stride + 106;
        if (w == 640) std::memcpy(o, in, 640 * 4);
        else for (u32 x = 0; x < 640; ++x) o[x] = in[x * w / 640];
    }
    nwindowSetCrop(nwindowGetDefault(), 0, 0, 853, std::max(1u, h));
}
void EndDrawing()
{
    if (g_out) framebufferEnd(&g_fb);
    g_out = nullptr;
    static u32 n = 0;
    if (++n % 300 == 0) std::fflush(stdout);
}
Image GenImageColor(int w, int h, Color c)
{
    auto *p = static_cast<u32 *>(std::malloc(size_t(w) * h * 4));
    u32 v; std::memcpy(&v, &c, 4); std::fill_n(p, size_t(w) * h, v); return {p, w, h, 1, 7};
}
void UnloadImage(Image i) { std::free(i.data); }
Texture2D LoadTextureFromImage(Image i)
{
    g_tex.w = i.width; g_tex.h = i.height; g_tex.px.resize(size_t(i.width) * i.height);
    Texture2D t{1, i.width, i.height, 1, 7}; UpdateTexture(t, i.data); return t;
}
void UpdateTexture(Texture2D, const void *p) { std::memcpy(g_tex.px.data(), p, g_tex.px.size() * 4); }
void UnloadTexture(Texture2D) {}

bool IsKeyDown(int) { return false; }
bool IsGamepadAvailable(int pad) { return pad == 0; }
bool IsGamepadButtonDown(int pad, int b)
{
    if (pad) return false;
    u64 m = 0;
    switch (b) {   // menurut letak tombol: B Switch = silang PS2
    case GAMEPAD_BUTTON_LEFT_FACE_UP: m = HidNpadButton_Up; break;
    case GAMEPAD_BUTTON_LEFT_FACE_RIGHT: m = HidNpadButton_Right; break;
    case GAMEPAD_BUTTON_LEFT_FACE_DOWN: m = HidNpadButton_Down; break;
    case GAMEPAD_BUTTON_LEFT_FACE_LEFT: m = HidNpadButton_Left; break;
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
    return (padGetButtons(&g_pad) & m) != 0;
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
