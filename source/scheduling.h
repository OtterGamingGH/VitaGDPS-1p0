#pragma once
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/cpu.h>

static inline int gd_affinity(int mask) {
    return sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(),mask);
}

// CapUnlocker allows CPU3. Retail kernels can reject it without a plugin.
static inline int gd_background_core(void) {
    if (gd_affinity(SCE_KERNEL_CPU_MASK_SYSTEM)>=0) return 3;
    if (gd_affinity(SCE_KERNEL_CPU_MASK_USER_2)>=0) return 2;
    return -1;
}
