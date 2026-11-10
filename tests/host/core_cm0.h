#ifndef HOST_CORE_CM0_SHIM_H
#define HOST_CORE_CM0_SHIM_H

/*
 * Laptop-only stand-in for the CMSIS core header.
 *
 * The test build compiles CMSIS-DSP with ARM_MATH_CM0, which makes arm_math.h
 * use its plain-C code paths instead of Cortex-M SIMD instructions, and then
 * include "core_cm0.h". This file sits first on the include path, so it is
 * picked up instead of the real one. It provides only the compiler macros and
 * the few intrinsics the plain-C paths use, written in portable C.
 *
 * Float results match the STM32 build up to normal floating-point rounding.
 */

#include <stdint.h>

#ifndef __ASM
#define __ASM __asm
#endif
#ifndef __INLINE
#define __INLINE inline
#endif
#ifndef __STATIC_INLINE
#define __STATIC_INLINE static inline
#endif
#ifndef __STATIC_FORCEINLINE
#define __STATIC_FORCEINLINE static inline __attribute__((always_inline))
#endif
#ifndef __ALIGNED
#define __ALIGNED(x) __attribute__((aligned(x)))
#endif
#ifndef __PACKED
#define __PACKED __attribute__((packed))
#endif

/* Count leading zeros (the CLZ instruction returns 32 for 0). */
static inline uint8_t __CLZ(uint32_t value)
{
    return (value == 0u) ? 32u : (uint8_t)__builtin_clz(value);
}

/* Signed saturate to a 'sat'-bit range (1..32). */
static inline int32_t __SSAT(int32_t val, uint32_t sat)
{
    if (sat >= 1u && sat <= 32u) {
        const int32_t max = (int32_t)((1ull << (sat - 1u)) - 1u);
        const int32_t min = -1 - max;
        if (val > max) return max;
        if (val < min) return min;
    }
    return val;
}

/* Unsigned saturate to a 'sat'-bit range (0..31). */
static inline uint32_t __USAT(int32_t val, uint32_t sat)
{
    if (sat <= 31u) {
        const uint32_t max = (uint32_t)((1ul << sat) - 1u);
        if (val > (int32_t)max) return max;
        if (val < 0) return 0u;
    }
    return (uint32_t)val;
}

#endif /* HOST_CORE_CM0_SHIM_H */
