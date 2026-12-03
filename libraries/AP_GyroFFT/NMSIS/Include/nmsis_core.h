/*
 * Minimal nmsis_core.h shim for the CH32H417 (QingKe V5F, rv32imafc) port.
 *
 * The vendored NMSIS-DSP headers (riscv_math_types.h) hard-include
 * "nmsis_core.h" for the compiler intrinsic definitions normally provided
 * by the NMSIS Core package, which is not available in this tree. This
 * shim supplies just what AP_GyroFFT / AP_HAL_ChibiOS DSP usage needs:
 *
 *  - the __STATIC_FORCEINLINE / __ALIGNED / __PACKED family of macros,
 *  - __RISCV_XLEN so the 64-bit paths in riscv_math_memory.h stay out,
 *  - __CLZ / __SSAT / __USAT (dsp/none.h only provides fallbacks for
 *    MSVC/Python builds, not for GCC cross-compilation),
 *  - __RISCV_FEATURE_UNALIGNED so riscv_math_memory.h uses memcpy
 *    instead of casting q31_t* to q63_t* (which trips -Wcast-align).
 */

#ifndef NMSIS_CORE_H_SHIM
#define NMSIS_CORE_H_SHIM

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* Static inline helpers expected by the riscv_math_*.h headers */
#define __STATIC_INLINE      static inline
#define __STATIC_FORCEINLINE static inline __attribute__((always_inline))
#define __ALIGNED(x)         __attribute__((aligned(x)))
#define __PACKED             __attribute__((packed))
#define __PACKED_STRUCT      struct __attribute__((packed))
#define __WEAK               __attribute__((weak))

/* XLEN of the target: QingKe V5F is an RV32 core */
#ifndef __RISCV_XLEN
#define __RISCV_XLEN 32
#endif

/*
 * Treat unaligned accesses as supported: routes read_q31x2/write_q31x2
 * in riscv_math_memory.h through memcpy instead of a q63_t pointer cast.
 */
#ifndef __RISCV_FEATURE_UNALIGNED
#define __RISCV_FEATURE_UNALIGNED 1
#endif

/* ARM-CMSIS style intrinsics implemented on GCC builtins */
__STATIC_FORCEINLINE uint8_t __CLZ(uint32_t data)
{
    if (data == 0U) {
        return 32U;
    }
    return (uint8_t)__builtin_clz(data);
}

__STATIC_FORCEINLINE int32_t __SSAT(int32_t val, uint32_t sat)
{
    if ((sat >= 1U) && (sat <= 32U)) {
        const int32_t max = (int32_t)((1U << (sat - 1U)) - 1U);
        const int32_t min = -1 - max;
        if (val > max) {
            return max;
        } else if (val < min) {
            return min;
        }
    }
    return val;
}

__STATIC_FORCEINLINE uint32_t __USAT(int32_t val, uint32_t sat)
{
    if (sat <= 31U) {
        const uint32_t max = ((1U << sat) - 1U);
        if (val > (int32_t)max) {
            return max;
        } else if (val < 0) {
            return 0U;
        }
    }
    return (uint32_t)val;
}

#ifdef __cplusplus
}
#endif

#endif /* NMSIS_CORE_H_SHIM */
