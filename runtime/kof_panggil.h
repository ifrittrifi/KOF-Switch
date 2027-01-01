// Jalur cepat panggilan antarfungsi. Dipakai kode yang sudah melewati tools/susun_panggilan.py.
#pragma once
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "kof_panas.h"

#define KOF_INLINE static inline __attribute__((always_inline))
#define KOF_DUGA(x) __builtin_expect(!!(x), 1)

extern const uint32_t g_ps2RecompiledFunctionTableBase;
extern const uint32_t g_ps2RecompiledFunctionTableSlotCount;
extern PS2Runtime::RecompiledFunction g_ps2RecompiledFunctionTable[];

// Operasi VU0 (tools/susun_panggilan.py): lajur terpilih dan siaran satu lajur, masing-masing satu instruksi NEON.
template <int M> KOF_INLINE __m128 kofLajur(__m128 lama, __m128 baru)       // bit 0 = x ... bit 3 = w
{
    if constexpr (M == 15) return baru;
    else return __builtin_shufflevector(lama, baru, M & 1 ? 4 : 0, M & 2 ? 5 : 1, M & 4 ? 6 : 2, M & 8 ? 7 : 3);
}
template <int K> KOF_INLINE __m128 kofSiar(__m128 v) { return __builtin_shufflevector(v, v, K, K, K, K); }

// Penjadwal EE diperiksa tiap 256 siklus tamu, bukan tiap panggilan. Hanya thread game yang memakainya.
inline constexpr int kKofJatah = 256;
extern int g_kofSisa;

KOF_INLINE bool kofCek(PS2Runtime *rt, int siklus)
{
    if (KOF_DUGA((g_kofSisa -= siklus) > 0)) return false;
    const uint32_t lewat = uint32_t(kKofJatah - g_kofSisa);
    g_kofSisa = kKofJatah;
    return rt->eeCheckpointDue(lewat);
}

// true = lanjut di pemanggil; false = alur pindah, pemanggil harus kembali ke penjadwal.
// pc == awal fungsi BUKAN tanda selesai: artinya fungsi itu dijeda penjadwal tepat di awal putarannya.
// Semua pembungkus stub sudah mengisi pc = ra.
KOF_INLINE bool kofPanggil(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt, PS2Runtime::RecompiledFunction fn,
                           uint32_t target, uint32_t lanjut)
{
    ctx->pc = target;
    if (kofCek(rt, 8)) return false;
    fn(rdram, ctx, rt);
    return KOF_DUGA(ctx->pc == lanjut);
}

KOF_INLINE PS2Runtime::RecompiledFunction kofCari(uint32_t target)
{
    const uint32_t slot = (target - g_ps2RecompiledFunctionTableBase) >> 2;
    return (target & 3u) == 0u && slot < g_ps2RecompiledFunctionTableSlotCount ? g_ps2RecompiledFunctionTable[slot] : nullptr;
}

KOF_INLINE bool kofPanggilReg(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt, uint32_t target, uint32_t asal, uint32_t lanjut)
{
    const auto fn = kofCari(target);
    if (__builtin_expect(fn == nullptr, 0))   // jalur lama: mencatat fungsi yang hilang
        return rt->dispatchGuestBranch(rdram, ctx, target, asal, lanjut, PS2Runtime::GuestBranchKind::IndirectCall, "JALR");
    return kofPanggil(rdram, ctx, rt, fn, target, lanjut);
}

// Lompatan keluar fungsi (tail call): jalankan di tempat supaya tumpukan host tidak dibongkar.
KOF_INLINE void kofLompat(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt, PS2Runtime::RecompiledFunction fn, uint32_t target)
{
    ctx->pc = target;
    if (kofCek(rt, 8)) return;
    fn(rdram, ctx, rt);
}

// Lompatan lewat register (tabel switch yang tidak terselesaikan): bisa berputar di fungsi yang sama, jadi
// tumpukan harus dibatasi. Lebih dari 64 tingkat, serahkan ke penjadwal.
extern int g_kofDalam;
KOF_INLINE void kofLompatReg(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt, uint32_t target, uint32_t asal)
{
    const auto fn = kofCari(target);
    if (__builtin_expect(fn == nullptr, 0)) {
        (void)rt->dispatchGuestBranch(rdram, ctx, target, asal, 0u, PS2Runtime::GuestBranchKind::IndirectJump, "JR");
        return;
    }
    ctx->pc = target;
    if (kofCek(rt, 8) || g_kofDalam >= 64) return;
    struct Jaga { Jaga() { ++g_kofDalam; } ~Jaga() { --g_kofDalam; } } jaga;   // tetap benar bila ada exception
    fn(rdram, ctx, rt);
}

// RAM tamu 32 MB dalam satu blok. Akses EE selalu rata, jadi tidak mungkin melewati tepi RAM: cukup satu AND.
template <class T> KOF_INLINE T kofBaca(const uint8_t *m, uint32_t a) { T v; __builtin_memcpy(&v, m + (a & PS2_RAM_MASK), sizeof v); return v; }
template <class T> KOF_INLINE void kofTulis(uint8_t *m, uint32_t a, T v) { __builtin_memcpy(m + (a & PS2_RAM_MASK), &v, sizeof v); }
#undef FAST_READ16
#undef FAST_READ32
#undef FAST_READ64
#undef FAST_READ128
#undef FAST_WRITE16
#undef FAST_WRITE32
#undef FAST_WRITE64
#undef FAST_WRITE128
#define FAST_READ16(a) kofBaca<uint16_t>(rdram, (uint32_t)(a))
#define FAST_READ32(a) kofBaca<uint32_t>(rdram, (uint32_t)(a))
#define FAST_READ64(a) kofBaca<uint64_t>(rdram, (uint32_t)(a))
#define FAST_READ128(a) kofBaca<__m128i>(rdram, (uint32_t)(a))
#define FAST_WRITE16(a, v) kofTulis<uint16_t>(rdram, (uint32_t)(a), (uint16_t)(v))
#define FAST_WRITE32(a, v) kofTulis<uint32_t>(rdram, (uint32_t)(a), (uint32_t)(v))
#define FAST_WRITE64(a, v) kofTulis<uint64_t>(rdram, (uint32_t)(a), (uint64_t)(v))
#define FAST_WRITE128(a, v) kofTulis<__m128i>(rdram, (uint32_t)(a), (v))

// Satu uji untuk RAM biasa (0x00-0x01FFFFFF). Topengnya muat langsung di instruksi tst, dan alamat yang lulus sudah pasti di
// dalam RAM sehingga tidak perlu di-AND lagi. Cermin tanpa cache (0x20-0x21FFFFFF), scratchpad, register, dan KSEG masuk
// jalur lambat yang tidak inline; cermin dan scratchpad diselesaikan di sana tanpa memanggil runtime.
#define KOF_LAMBAT __attribute__((noinline, cold))
extern uint8_t *g_kofScratch;
KOF_INLINE bool kofRam(uint32_t a) { return KOF_DUGA((a & 0xFE000000u) == 0u); }
template <class T> KOF_INLINE uint8_t *kofDekat(uint8_t *rdram, uint32_t a)
{
    if ((a & 0xDE000000u) == 0u) return rdram + (a & PS2_RAM_MASK);
    if (a - 0x70000000u < 0x4000u && (a & (sizeof(T) - 1u)) == 0u) return g_kofScratch + (a - 0x70000000u);
    return nullptr;
}
template <class T> KOF_LAMBAT T kofBacaL(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt, uint32_t a)
{
    if (const uint8_t *p = kofDekat<T>(rdram, a)) { T v; __builtin_memcpy(&v, p, sizeof v); return v; }
    if (!PS2Runtime::isSpecialAddress(a)) return kofBaca<T>(rdram, a);
    if constexpr (sizeof(T) == 1) return rt->Load8(rdram, ctx, a);
    else if constexpr (sizeof(T) == 2) return rt->Load16(rdram, ctx, a);
    else if constexpr (sizeof(T) == 4) return rt->Load32(rdram, ctx, a);
    else if constexpr (sizeof(T) == 8) return rt->Load64(rdram, ctx, a);
    else return rt->Load128(rdram, ctx, a);
}
template <class T> KOF_LAMBAT void kofTulisL(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt, uint32_t a, T v)
{
    if constexpr (sizeof(T) != 4)                        // tulis 32 bit ke scratchpad juga memeriksa DMA yang selesai: lewat runtime
        if (uint8_t *p = kofDekat<T>(rdram, a)) { __builtin_memcpy(p, &v, sizeof v); return; }
    if (!PS2Runtime::isSpecialAddress(a)) return kofTulis<T>(rdram, a, v);
    if constexpr (sizeof(T) == 1) rt->Store8(rdram, ctx, a, v);
    else if constexpr (sizeof(T) == 2) rt->Store16(rdram, ctx, a, v);
    else if constexpr (sizeof(T) == 4) rt->Store32(rdram, ctx, a, v);
    else if constexpr (sizeof(T) == 8) rt->Store64(rdram, ctx, a, v);
    else rt->Store128(rdram, ctx, a, v);
}
template <class T> KOF_INLINE T kofR(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt, uint32_t a)
{
    if (kofRam(a)) { T v; __builtin_memcpy(&v, rdram + a, sizeof v); return v; }
    return kofBacaL<T>(rdram, ctx, rt, a);
}
template <class T> KOF_INLINE void kofW(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt, uint32_t a, T v)
{
    if (kofRam(a)) __builtin_memcpy(rdram + a, &v, sizeof v); else kofTulisL<T>(rdram, ctx, rt, a, v);
}
#undef READ8
#undef READ16
#undef READ32
#undef READ64
#undef READ128
#undef WRITE8
#undef WRITE16
#undef WRITE32
#undef WRITE64
#undef WRITE128
#define READ8(a) kofR<uint8_t>(rdram, ctx, runtime, (uint32_t)(a))
#define READ16(a) kofR<uint16_t>(rdram, ctx, runtime, (uint32_t)(a))
#define READ32(a) kofR<uint32_t>(rdram, ctx, runtime, (uint32_t)(a))
#define READ64(a) kofR<uint64_t>(rdram, ctx, runtime, (uint32_t)(a))
#define READ128(a) kofR<__m128i>(rdram, ctx, runtime, (uint32_t)(a))
#define WRITE8(a, v) kofW<uint8_t>(rdram, ctx, runtime, (uint32_t)(a), (uint8_t)(v))
#define WRITE16(a, v) kofW<uint16_t>(rdram, ctx, runtime, (uint32_t)(a), (uint16_t)(v))
#define WRITE32(a, v) kofW<uint32_t>(rdram, ctx, runtime, (uint32_t)(a), (uint32_t)(v))
#define WRITE64(a, v) kofW<uint64_t>(rdram, ctx, runtime, (uint32_t)(a), (uint64_t)(v))
#define WRITE128(a, v) kofW<__m128i>(rdram, ctx, runtime, (uint32_t)(a), (v))

// Register umum: baca dan tulis 64 bit bawahnya saja, tanpa memuat-mencampur-menyimpan 128 bit.
#define KOF_G64(c, i) (*reinterpret_cast<int64_t *>(&(c)->r[i]))
#define KOF_G32(c, i) (*reinterpret_cast<int32_t *>(&(c)->r[i]))
#undef GPR_U32
#undef GPR_S32
#undef GPR_U64
#undef GPR_S64
#undef SET_GPR_U32
#undef SET_GPR_ZE32
#undef SET_GPR_S32
#undef SET_GPR_U64
#undef SET_GPR_S64
#define GPR_U32(c, i) ((i) == 0 ? 0u : (uint32_t)KOF_G32(c, i))
#define GPR_S32(c, i) ((i) == 0 ? 0 : KOF_G32(c, i))
#define GPR_U64(c, i) ((i) == 0 ? 0ull : (uint64_t)KOF_G64(c, i))
#define GPR_S64(c, i) ((i) == 0 ? (int64_t)0 : KOF_G64(c, i))
#define SET_GPR_U32(c, i, v) do { const int64_t _v = (int64_t)(int32_t)(v); if ((i) != 0) KOF_G64(c, i) = _v; } while (0)
#define SET_GPR_S32(c, i, v) SET_GPR_U32(c, i, v)
#define SET_GPR_ZE32(c, i, v) do { const int64_t _v = (int64_t)(uint32_t)(v); if ((i) != 0) KOF_G64(c, i) = _v; } while (0)
#define SET_GPR_U64(c, i, v) do { const int64_t _v = (int64_t)(v); if ((i) != 0) KOF_G64(c, i) = _v; } while (0)
#define SET_GPR_S64(c, i, v) SET_GPR_U64(c, i, v)
