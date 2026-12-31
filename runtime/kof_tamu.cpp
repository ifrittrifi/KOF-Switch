// Kait per vblank di thread game: cheat (config.ini) dan alat bantu simulasi. Dipanggil EeScheduler::completeVSync.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
void kofCheat(uint8_t *ram, uint64_t vsync);
#ifndef SWITCH
void kofAwas(uint8_t *ram, uint64_t vsync);
#endif
void kofTiapVblank(uint8_t *ram, uint64_t vsync)
{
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
    kofCheat(ram, vsync);
}
