// KOF_PROFIL=berkas : contoh pc tiap 1 ms waktu CPU, dibaca dengan tools/baca_profil.py
#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <sys/time.h>
#include <ucontext.h>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>
#include <string>
#include <cstring>
extern std::atomic<uint64_t> g_kofVsync;
extern void (*g_utasMulai)(const char *);
namespace {
constexpr unsigned N = 1u << 20;
uint64_t g_mulai = 0; std::string g_nama[8]; int g_id[8]; std::atomic<int> g_nn{0};
void catatUtas(const char *n) { const int i = g_nn.fetch_add(1); if (i < 8) { g_id[i] = gettid(); g_nama[i] = n; } }
uint64_t g_s[N]; int g_t[N]; std::atomic<unsigned> g_n{0};
void ambil(int, siginfo_t *, void *u)
{
    if (g_kofVsync.load(std::memory_order_relaxed) < g_mulai) return;
    const unsigned i = g_n.fetch_add(1);
    const uint64_t pc = static_cast<ucontext_t *>(u)->uc_mcontext.gregs[REG_RIP];
    g_s[i & (N - 1)] = pc; g_t[i & (N - 1)] = gettid();
}
}
extern "C" char __executable_start;
void kofProfilMulai()
{
    if (!std::getenv("KOF_PROFIL")) return;
    if (const char *e = std::getenv("KOF_PROFIL_MULAI")) g_mulai = std::strtoull(e, nullptr, 10);
    g_utasMulai = catatUtas;
    struct sigaction a{}; a.sa_sigaction = ambil; a.sa_flags = SA_SIGINFO | SA_RESTART; sigaction(SIGPROF, &a, nullptr);
    itimerval t{{0, 1000}, {0, 1000}}; setitimer(ITIMER_PROF, &t, nullptr);
}
void kofProfilSelesai()
{
    const char *p = std::getenv("KOF_PROFIL");
    if (!p) return;
    itimerval t{}; setitimer(ITIMER_PROF, &t, nullptr);
    FILE *f = std::fopen(p, "w");
    const unsigned n = g_n < N ? unsigned(g_n) : N;
    for (unsigned i = 0; i < n; ++i) {
        const char *u = "lain"; for (int k = 0; k < g_nn && k < 8; ++k) if (g_id[k] == g_t[i]) u = g_nama[k].c_str();
        Dl_info d{}; const bool luar = dladdr(reinterpret_cast<void *>(g_s[i]), &d) && d.dli_fbase != &__executable_start;
        if (luar) std::fprintf(f, "%s @%s:%s\n", u, d.dli_fname ? strrchr(d.dli_fname, '/') : "?", d.dli_sname ? d.dli_sname : "?");
        else std::fprintf(f, "%s %llx\n", u, (unsigned long long)(g_s[i] - reinterpret_cast<uint64_t>(&__executable_start)));
    }
    std::fclose(f);
}
