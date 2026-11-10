#ifndef DSP_MATH_H
#define DSP_MATH_H

/*
 * Include this instead of arm_math.h.
 *
 * On the STM32, the device header has to come first so CMSIS-DSP sees the
 * right core settings (FPU present, etc.). In the laptop test build
 * (HOST_BUILD) there is no device header, and CMSIS-DSP is built from source
 * in plain C. See tests/README.md.
 */
#ifndef HOST_BUILD
#include "stm32f7xx.h"
#endif

#include "arm_math.h"
#include "arm_const_structs.h"   /* ready-made FFT setups, e.g. arm_cfft_sR_f32_len1024 */

#endif /* DSP_MATH_H */
