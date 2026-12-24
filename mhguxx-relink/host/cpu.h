// Excerpt from MHGUXX-Relink bda3906c runtime/cpu.h, see LICENSE.
// Guest CPU state (AArch32) and helpers used by recompiled code.
//
// Guest memory is a 4 GB window at GUEST_BASE: guest address a lives at host address GUEST_BASE + a. Recompiled
// code reaches it through the LD / ST macros only, so the guest's 32-bit address arithmetic wraps exactly as on
// hardware and nothing outside the window can be touched.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(__OHOS__)
extern uint64_t g_guest_base;        // chosen at load time by platform/ohos.c (39-bit user space, MAP_FIXED probe)
#define GUEST_BASE (g_guest_base)
#elif defined(__ANDROID__)
#define GUEST_BASE 0x1000000000ull   // 64 GB: most Android kernels give a process 512 GB (39-bit addresses), and map
                                     // its libraries and heap near the top of that
#else
#define GUEST_BASE 0x10000000000ull  // 1 TB: claimed at startup (runtime/main.c)
#endif

typedef struct __attribute__((aligned(16))) Cpu {
    uint32_t r[16];          // 0: r0-r14 (r13 sp, r14 lr); r[15] unused (pc reads are constants)
    uint32_t pc;             // 64: target of an indirect branch, for rt_dispatch
    uint32_t nf, zf, cf, vf; // 68: APSR flags, each 0 or 1
    uint32_t qf;             // 84: sticky saturation flag
    uint32_t ge;             // 88: GE[3:0] (parallel add/sub, SEL)
    uint32_t fpscr;          // 92: guest FPSCR (rounding mode, FZ, DN, cumulative flags; NZCV of the last VCMP)
    uint32_t tpidruro;       // 96: TPIDRURO (Horizon: the thread's TLS block)
    uint32_t tpidrurw;       // 100: TPIDRURW (user read/write thread register)
    uint32_t excl_addr;      // 104: exclusive monitor address (~0: open)
    uint32_t _pad0;
    uint64_t excl_val;       // 112: value loaded by the last exclusive load
    void *thread;            // 120: runtime thread object
    uint8_t _pad[256 - 128];
    union {                  // 256: VFP / Advanced SIMD register file: s0-s31 overlay d0-d15, q0-q15 = d pairs
        uint64_t d[32];
        uint32_t s[64];
        float f[64];
        double df[32];
        uint8_t b[256];
        uint16_t h[128];
    } v;
} Cpu;

_Static_assert(offsetof(Cpu, pc) == 64, "pc");
_Static_assert(offsetof(Cpu, nf) == 68, "nf");
_Static_assert(offsetof(Cpu, tpidruro) == 96, "tpidruro");
_Static_assert(offsetof(Cpu, v) == 256, "v");

typedef void (*GuestFn)(Cpu *);

// ---- runtime services (runtime/*.c)
void rt_dispatch(Cpu *c);                 // call the function at c->pc
void rt_svc(Cpu *c, uint32_t imm, uint32_t pc);
void rt_bkpt(Cpu *c, uint32_t imm, uint32_t pc) __attribute__((noreturn));
void rt_udf(Cpu *c, uint32_t pc) __attribute__((noreturn));
void rt_thumb(Cpu *c, uint32_t pc) __attribute__((noreturn));
uint64_t rt_ticks(void);

// ---- memory
typedef uint16_t __attribute__((aligned(1), may_alias)) u16u;
typedef uint32_t __attribute__((aligned(1), may_alias)) u32u;
typedef uint64_t __attribute__((aligned(1), may_alias)) u64u;
typedef float __attribute__((aligned(1), may_alias)) f32u;
typedef double __attribute__((aligned(1), may_alias)) f64u;
typedef uint8_t __attribute__((may_alias)) u8a;

#define G2H(a) ((void *)(uintptr_t)(GUEST_BASE + (uint32_t)(a)))   // guest address -> host pointer
#define H2G(p) ((uint32_t)((uintptr_t)(p) - GUEST_BASE))          // host pointer into the window -> guest address

#define LD8(a)  (*(const u8a *)G2H(a))
#define LD16(a) (*(const u16u *)G2H(a))
#define LD32(a) (*(const u32u *)G2H(a))
#define LD64(a) (*(const u64u *)G2H(a))
#define LDF(a)  (*(const f32u *)G2H(a))
#define LDD(a)  (*(const f64u *)G2H(a))
#define ST8(a, x)  (*(u8a *)G2H(a) = (uint8_t)(x))
#define ST16(a, x) (*(u16u *)G2H(a) = (uint16_t)(x))
#define ST32(a, x) (*(u32u *)G2H(a) = (uint32_t)(x))
#define ST64(a, x) (*(u64u *)G2H(a) = (uint64_t)(x))
#define STF(a, x)  (*(f32u *)G2H(a) = (x))
#define STD(a, x)  (*(f64u *)G2H(a) = (x))
