#include <stdint.h>
#include "cpu.h"

struct cpuid_regs {
    uint32_t eax, ebx, ecx, edx;
};

static int cpuid_available(void)
{
#if defined(__i386__)
    uint32_t before, after, changed;
    __asm__ volatile(
        "pushfl\n\t"
        "popl %0\n\t"
        : "=r"(before) :: "memory");
    changed = before ^ (1u << 21);
    __asm__ volatile(
        "pushl %1\n\t"
        "popfl\n\t"
        "pushfl\n\t"
        "popl %0\n\t"
        "pushl %2\n\t"
        "popfl\n\t"
        : "=&r"(after) : "r"(changed), "r"(before) : "memory", "cc");
    return ((before ^ after) & (1u << 21)) != 0;
#else
    return 1;
#endif
}

static void cpuid(uint32_t leaf, uint32_t subleaf, struct cpuid_regs* r)
{
    __asm__ volatile("cpuid"
                     : "=a"(r->eax), "=b"(r->ebx),
                       "=c"(r->ecx), "=d"(r->edx)
                     : "a"(leaf), "c"(subleaf));
}

uint32_t cpu_core_count(void)
{
    if (!cpuid_available()) return 1;

    struct cpuid_regs r;
    cpuid(0, 0, &r);
    uint32_t max_basic = r.eax;

    // AMD extended leaf 0x80000008 reports physical cores minus one.
    int is_amd = r.ebx == 0x68747541u && r.edx == 0x69746E65u &&
                 r.ecx == 0x444D4163u; // "AuthenticAMD"
    if (is_amd) {
        cpuid(0x80000000u, 0, &r);
        uint32_t max_extended = r.eax;
        if (max_extended >= 0x80000008u) {
            cpuid(0x80000008u, 0, &r);
            uint32_t cores = (r.ecx & 0xFFu) + 1u;
            if (cores && cores <= 256) return cores;
        }
    }

    // Intel and compatible CPUs: deterministic cache leaf, subleaf 0.
    if (max_basic >= 4) {
        cpuid(4, 0, &r);
        if ((r.eax & 0x1Fu) != 0) {
            uint32_t cores = ((r.eax >> 26) & 0x3Fu) + 1u;
            if (cores && cores <= 256) return cores;
        }
    }

    // Non-AMD CPUs may expose the extended topology count as well.
    cpuid(0x80000000u, 0, &r);
    if (r.eax >= 0x80000008u) {
        cpuid(0x80000008u, 0, &r);
        uint32_t cores = (r.ecx & 0xFFu) + 1u;
        if (cores && cores <= 256) return cores;
    }

    // Last resort: report logical processors in the package.
    if (max_basic >= 1) {
        cpuid(1, 0, &r);
        uint32_t logical = (r.ebx >> 16) & 0xFFu;
        if (logical) return logical;
    }
    return 1;
}
