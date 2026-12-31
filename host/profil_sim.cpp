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
namespace {
constexpr unsigned N = 1u << 20;
uint64_t g_s[N]; std::atomic<unsigned> g_n{0};
void ambil(int, siginfo_t *, void *u)
{
    const unsigned i = g_n.fetch_add(1);
    const uint64_t pc = static_cast<ucontext_t *>(u)->uc_mcontext.gregs[REG_RIP];
    g_s[i & (N - 1)] = pc;
}
}
extern "C" char __executable_start;
void kofProfilMulai()
{
    if (!std::getenv("KOF_PROFIL")) return;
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
    for (unsigned i = 0; i < n; ++i) std::fprintf(f, "%llx\n", (unsigned long long)(g_s[i] - reinterpret_cast<uint64_t>(&__executable_start)));
    std::fclose(f);
}
