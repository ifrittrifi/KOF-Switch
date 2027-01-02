// Host tanpa layar untuk simulasi di PC / GitHub Actions.
//   KOF_DETIK=60          berhenti setelah sekian detik
//   KOF_POTRET=dir:detik  simpan potret .ppm tiap sekian detik
//   KOF_TEKAN=60:4000,63:4000   detik:bit (heksadesimal), ditahan 0,2 detik
// Bit: urutan standar PS2: 0001 select 0002 L3 0004 R3 0008 start 0010 atas 0020 kanan 0040 bawah 0080 kiri
//      0100 L2 0200 R2 0400 L1 0800 R1 1000 segitiga 2000 bulat 4000 silang 8000 kotak
#include "raylib.h"
#include "perekam.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

extern std::atomic<uint64_t> g_kofVsync;
static const bool g_simPotret = std::getenv("KOF_GSCPU") == nullptr;   // potret diurus layar_sim.cpp

namespace {
using Clock = std::chrono::steady_clock;
Clock::time_point g_start, g_next;
bool g_ready = false;
int g_w = 1280, g_h = 720;
struct Press { double t; unsigned bits; };
std::vector<Press> g_press;
double g_limit = 0, g_every = 0, g_nextShot = 0;
std::string g_dir;
struct Tex { int w = 0, h = 0; std::vector<unsigned char> px; } g_tex;
Rectangle g_src{};
std::atomic<bool> g_audioRun{false};
std::thread g_audio;
AudioCallback g_cb = nullptr;

double now() { return double(g_kofVsync.load(std::memory_order_relaxed)) / 60.0; }   // detik game, bukan detik nyata
unsigned held()
{
    unsigned b = 0;
    const double t = now();
    for (const Press &p : g_press)
        if (t >= p.t && t < p.t + 0.2) b |= p.bits;
    return b;
}
void shot(double t)
{
    char name[512];
    std::snprintf(name, sizeof name, "%s/%07.2f.ppm", g_dir.c_str(), t);
    FILE *f = std::fopen(name, "wb");
    if (!f) return;
    const int w = std::min<int>(g_tex.w, int(g_src.width)), h = std::min<int>(g_tex.h, int(g_src.height));
    std::fprintf(f, "P6\n%d %d\n255\n", w, h);
    std::vector<unsigned char> row(size_t(w) * 3);
    for (int y = 0; y < h; ++y) {
        const unsigned char *s = g_tex.px.data() + size_t(y) * g_tex.w * 4;
        for (int x = 0; x < w; ++x) std::memcpy(&row[size_t(x) * 3], s + x * 4, 3);
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
}
}

void SetConfigFlags(unsigned) {}
void SetTargetFPS(int) {}
void kofPasangCekSp();
void kofProfilMulai();
void kofProfilSelesai();
void InitWindow(int w, int h, const char *title)
{
    g_w = w; g_h = h; g_start = g_next = Clock::now(); g_ready = true;
    if (const char *e = std::getenv("KOF_DETIK")) g_limit = std::atof(e);
    if (const char *e = std::getenv("KOF_POTRET")) {
        const std::string s = e; const size_t c = s.rfind(':');
        g_dir = s.substr(0, c); g_every = c == std::string::npos ? 5 : std::atof(s.c_str() + c + 1);
    }
    if (const char *e = std::getenv("KOF_TEKAN"))
        for (const char *p = e; *p;) {
            char *q; Press k{}; k.t = std::strtod(p, &q);
            if (*q != ':') break;
            k.bits = unsigned(std::strtoul(q + 1, &q, 16)); g_press.push_back(k);
            p = *q == ',' ? q + 1 : q;
            if (*q && *q != ',') break;
        }
    std::printf("[sim] %s\n", title);
    kofPasangCekSp();
    kofProfilMulai();
}
void CloseWindow() { g_ready = false; kofProfilSelesai(); perekam::selesai(); }
bool IsWindowReady() { return g_ready; }
bool WindowShouldClose() { return g_limit > 0 && now() >= g_limit; }
int GetScreenWidth() { return g_w; }
int GetScreenHeight() { return g_h; }
void BeginDrawing() {}
void ClearBackground(Color) {}
void EndDrawing()
{
    if (g_every > 0 && !g_simPotret && now() >= g_nextShot) { shot(now()); while (g_nextShot <= now()) g_nextShot += g_every; }   // g_vNext
    g_next += std::chrono::microseconds(16667);
    if (g_next < Clock::now()) g_next = Clock::now(); else std::this_thread::sleep_until(g_next);
}
Image GenImageColor(int w, int h, Color c)
{
    auto *p = static_cast<unsigned char *>(std::malloc(size_t(w) * h * 4));
    for (size_t i = 0; i < size_t(w) * h; ++i) std::memcpy(p + i * 4, &c, 4);
    return {p, w, h, 1, 7};
}
void UnloadImage(Image i) { std::free(i.data); }
Texture2D LoadTextureFromImage(Image i)
{
    g_tex.w = i.width; g_tex.h = i.height; g_tex.px.resize(size_t(i.width) * i.height * 4);
    Texture2D t{1, i.width, i.height, 1, 7}; UpdateTexture(t, i.data); return t;
}
void UpdateTexture(Texture2D, const void *p) { std::memcpy(g_tex.px.data(), p, g_tex.px.size()); }
void UnloadTexture(Texture2D) {}
void DrawTexturePro(Texture2D, Rectangle s, Rectangle, Vector2, float, Color) { g_src = s; }

bool IsKeyDown(int) { return false; }
bool IsGamepadAvailable(int pad) { return pad == 0; }
bool IsGamepadButtonDown(int pad, int b)
{
    if (pad) return false;
    unsigned m = 0;
    switch (b) {
    case GAMEPAD_BUTTON_LEFT_FACE_UP: m = 0x10; break;
    case GAMEPAD_BUTTON_LEFT_FACE_RIGHT: m = 0x20; break;
    case GAMEPAD_BUTTON_LEFT_FACE_DOWN: m = 0x40; break;
    case GAMEPAD_BUTTON_LEFT_FACE_LEFT: m = 0x80; break;
    case GAMEPAD_BUTTON_RIGHT_FACE_UP: m = 0x1000; break;
    case GAMEPAD_BUTTON_RIGHT_FACE_RIGHT: m = 0x2000; break;
    case GAMEPAD_BUTTON_RIGHT_FACE_DOWN: m = 0x4000; break;
    case GAMEPAD_BUTTON_RIGHT_FACE_LEFT: m = 0x8000; break;
    case GAMEPAD_BUTTON_LEFT_TRIGGER_1: m = 0x400; break;
    case GAMEPAD_BUTTON_RIGHT_TRIGGER_1: m = 0x800; break;
    case GAMEPAD_BUTTON_LEFT_TRIGGER_2: m = 0x100; break;
    case GAMEPAD_BUTTON_RIGHT_TRIGGER_2: m = 0x200; break;
    case GAMEPAD_BUTTON_MIDDLE_LEFT: m = 1; break;
    case GAMEPAD_BUTTON_LEFT_THUMB: m = 2; break;
    case GAMEPAD_BUTTON_RIGHT_THUMB: m = 4; break;
    case GAMEPAD_BUTTON_MIDDLE_RIGHT: m = 8; break;
    default: break;
    }
    return (held() & m) != 0;
}
float GetGamepadAxisMovement(int, int) { return 0; }

// Suara dikosongkan dengan laju 48 kHz supaya antrean runtime tetap berjalan.
void InitAudioDevice() {}
void CloseAudioDevice() {}
bool IsAudioDeviceReady() { return g_ready; }
AudioStream LoadAudioStream(unsigned r, unsigned s, unsigned c) { return {&g_audio, nullptr, r, s, c}; }
bool IsAudioStreamValid(AudioStream s) { return s.buffer != nullptr; }
void SetAudioStreamCallback(AudioStream, AudioCallback cb) { g_cb = cb; }
void PlayAudioStream(AudioStream)
{
    if (!g_cb || g_audioRun.exchange(true)) return;
    g_audio = std::thread([] {
        std::vector<int16_t> b(1024 * 2); auto t = Clock::now();
        while (g_audioRun) { g_cb(b.data(), 1024); t += std::chrono::microseconds(21333); std::this_thread::sleep_until(t); }
    });
}
void StopAudioStream(AudioStream) { if (g_audioRun.exchange(false) && g_audio.joinable()) g_audio.join(); }
void UnloadAudioStream(AudioStream s) { StopAudioStream(s); }
