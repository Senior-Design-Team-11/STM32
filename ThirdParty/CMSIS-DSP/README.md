# CMSIS-DSP

ARM's signal-processing library (FFTs, filters, vector math), tuned for Cortex-M.

- **Version:** CMSIS 5.4.0 / CMSIS-DSP 1.5.x, copied from `STM32Cube_FW_F7_V1.17.4/Drivers/CMSIS`.
- **License:** Apache 2.0 (`LICENSE.txt`).

| Folder | Used by |
|---|---|
| `Include/` | both builds |
| `Lib/GCC/libarm_cortexM7lfsp_math.a` | the STM32 firmware: precompiled for Cortex-M7, single-precision hard float (`-mfpu=fpv5-sp-d16 -mfloat-abi=hard`) |
| `Source/` | the laptop test build only (`tests/`), compiled from source |

It lives here rather than in `Drivers/` so that regenerating code from the `.ioc` in
CubeMX can't delete or overwrite it.

In code, include `dsp_math.h` (in `Core/Inc/dsp/`) instead of `arm_math.h`.
