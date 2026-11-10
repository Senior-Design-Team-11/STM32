# Laptop tests

Unit tests for the code that doesn't touch hardware, built with the laptop's own
compiler and run on the laptop. No board needed.

```sh
tests/run_tests.sh             # build + run everything
tests/run_tests.sh -R cmsis    # run only tests whose name contains "cmsis"
tests/run_tests.sh --clean     # rebuild from scratch
```

It uses `cmake` from your PATH, or the copy that comes with the STM32Cube VS Code
extension. Output goes to `build/host-tests/`.

## What gets built

- **Our pure-logic code:** every `.c` file in `Core/Src/dsp/`, `Core/Src/protocol/`
  and `Core/Src/loc/`. Code in these folders must not include HAL or `main.h`, so it
  compiles on both the STM32 and the laptop. Hardware access stays in `drivers/` and `rf/`.
- **CMSIS-DSP**, compiled from source in plain C (see below).
- **One test program per `tests/test_*.c` file.** To add a test, create
  `tests/test_<thing>.c` with a `main()`. It's picked up automatically.

Tests are built with AddressSanitizer and UBSan, so out-of-bounds writes and
similar bugs fail loudly. Turn that off with `-DCTRLF_SANITIZE=OFF` if needed.

## Writing a test

```c
#include "unit.h"
#include "hop_sched.h"      // your module's header, from Core/Inc/<area>/

static void test_never_repeats_back_to_back(void) {
    CHECK(hop_next() != hop_next());
}

int main(void) {
    RUN(test_never_repeats_back_to_back);
    return UNIT_SUMMARY();
}
```

`CHECK(cond)`, `CHECK_EQ_INT(actual, expected)` and `CHECK_NEAR(actual, expected, tol)`
print the file and line of any failure and keep going.

## CMSIS-DSP on the laptop

Include it with `#include "dsp_math.h"`, never `arm_math.h` directly. On the STM32
that header pulls in the device header first. In this build (`HOST_BUILD`) it doesn't.

The laptop build compiles the library with `ARM_MATH_CM0`, which uses its portable C
code instead of Cortex-M SIMD instructions. Two small stand-ins in `tests/host/` make
that possible: `core_cm0.h` (compiler macros plus a few intrinsics) and
`arm_bitreversal_host.c` (a C version of an FFT helper that is assembly on the STM32).
Float results match the STM32 up to normal rounding. Fixed-point (q15/q31) results
can differ slightly, because the STM32 uses SIMD instructions for those.

Avoid the `arm_circularWrite_*` / `arm_circularRead_*` helpers in laptop tests. They
cast pointers to 32-bit integers, which breaks on a 64-bit laptop.
