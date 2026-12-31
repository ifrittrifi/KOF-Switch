// KOF_AWAS=817e84:8:3000  : catat fungsi yang membaca/menulis alamat tamu itu sejak vblank ke-3000 (hanya simulasi).
// Halaman dikunci; tiap akses yang gagal dicatat, dijalankan satu instruksi, lalu dikunci lagi.
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sys/mman.h>
#include <ucontext.h>
extern "C" char __executable_start;
namespace {
uint8_t *g_hal; uint32_t g_a, g_n; uint8_t *g_ram; struct C { uint64_t pc; uint32_t al; bool w; int n; }; C g_c[4096]; int g_k;
void gagal(int, siginfo_t *si, void *u)
{
    auto *c = static_cast<ucontext_t *>(u); auto *p = static_cast<uint8_t *>(si->si_addr);
    if (p < g_hal || p >= g_hal + 4096) { signal(SIGSEGV, SIG_DFL); return; }
    const uint32_t a = uint32_t(p - g_ram);
    if (a + 16 > g_a && a < g_a + g_n) {
        const uint64_t pc = c->uc_mcontext.gregs[REG_RIP]; const bool w = c->uc_mcontext.gregs[REG_ERR] & 2; int i = 0;
        while (i < g_k && !(g_c[i].pc == pc && g_c[i].al == a && g_c[i].w == w)) ++i;
        if (i == g_k && g_k < 4096) g_c[g_k++] = {pc, a, w, 0};
        ++g_c[i].n;
    }
    mprotect(g_hal, 4096, PROT_READ | PROT_WRITE); c->uc_mcontext.gregs[REG_EFL] |= 0x100;
}
void langkah(int, siginfo_t *, void *u) { static_cast<ucontext_t *>(u)->uc_mcontext.gregs[REG_EFL] &= ~0x100ll; mprotect(g_hal, 4096, PROT_NONE); }
void lapor() { mprotect(g_hal, 4096, PROT_READ | PROT_WRITE); if (FILE *f = std::fopen("/tmp/awas.txt", "w")) { for (int i = 0; i < g_k; ++i) std::fprintf(f, "%llx %x %c %d\n", (unsigned long long)(g_c[i].pc - reinterpret_cast<uint64_t>(&__executable_start)), g_c[i].al, g_c[i].w ? 'W' : 'R', g_c[i].n); std::fclose(f); } }
}
void kofAwas(uint8_t *ram, uint64_t v)
{
    static const char *e = std::getenv("KOF_AWAS"); if (!e) return;
    unsigned a, n; unsigned long long m, s = ~0ull; if (std::sscanf(e, "%x:%u:%llu:%llu", &a, &n, &m, &s) < 3) return;
    if (v == s) { lapor(); return; }
    if (v != m) return;
    g_ram = ram; g_a = a; g_n = n; g_hal = ram + (a & ~4095u);
    if (reinterpret_cast<uintptr_t>(g_hal) & 4095) { std::fprintf(stderr, "[awas] RAM tidak rata halaman\n"); return; }
    struct sigaction x{}; x.sa_flags = SA_SIGINFO; x.sa_sigaction = gagal; sigaction(SIGSEGV, &x, nullptr); x.sa_sigaction = langkah; sigaction(SIGTRAP, &x, nullptr); mprotect(g_hal, 4096, PROT_NONE);
}
