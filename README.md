# CTRL+RF scanner firmware

Firmware for the CTRL+RF handheld scanner (STM32F746, Team 11). The scanner sends a
902–928 MHz carrier. A passive tag reflects it back while switching it on and off (backscatter),
and the scanner listens for that switching to identify, find and point at the tag.

Status and test results: [PROGRESS.md](PROGRESS.md).

## Where to start reading

1. `Core/Src/main.c` sets up the clocks and peripherals, then runs a loop that calls three things forever:
   `Scanner_Update()` (touchscreen UI), `PointFinder_Update()` (IMU arrow), `RfTest_Poll()` (laptop commands + RF safety timer).
2. `Core/Src/app/scanner.c` contains every screen (Home, Keyboard, Finding, List, Details) and what each touch does.
3. `Core/Src/app/scanner_diag.c` is the **DEV** menu, where the scanner actually talks to a tag (pilot SNR, read ID, AM downlink).
4. `Core/Src/app/locate.c` does live direction finding. It glues the radio, the DSP and the localization code together.

## Folder map

```
Core/
  Src/main.c          entry point + CubeMX-generated peripheral setup
  Src/stm32f7xx_it.c  interrupt/fault handlers (every fault turns RF off first)
  Src/app/            what the user sees and the top-level behaviour
    scanner.c           touchscreen UI and screen navigation
    scanner_diag.c      DEV menu: pilot SNR, READ ID, AM downlink, channel/rate/depth
    bench_link.h        tag ID uplink decoder (tone-length symbols + CRC)
    bench_dsp.h         quick pilot/ID tone detector used by the DEV menu
    pointfinder.c       IMU heading -> Finding-screen arrow
    locate.c            live direction finding (radio + DSP + loc_track)
    rf_test.c           laptop-over-SWD command mailbox (rftest.sh) + I/Q capture
    display_tests.c     screen/touch/IMU self-tests (unused in normal builds)
  Src/drivers/        board peripherals
    ili9341.c           320x240 TFT display (SPI1)
    ft6206.c            capacitive touch controller (I2C1)
    bno055.c            9-axis IMU, gives compass heading (I2C1)
    scanner_hw.c        DMA, sample timer (TIM2), downlink chip timer (TIM6), RF emergency-off
    capture_ram.c       RAM buffer that the laptop reads raw I/Q from over SWD
  Src/rf/             radio chips
    lmx2571.c / _regs.c PLL synthesizer: makes the 902–928 MHz carrier (TX + RX LO)
    pe43711.c           step attenuator: sets TX power and does AM for the downlink
    rf_tx.c             PA power-up/down sequence + 2-minute safety timeout
    rf_bus.c            shared bit-banged config bus for the PLL and attenuator
    ad7380.c            dual 16-bit ADC that samples the I and Q receive signals
  Src/dsp/            signal processing (pure C, no HAL, unit-tested on the laptop)
    dsp_frontend.c      Stage 4: drop settling samples, clip check, low-pass + decimate
    dsp_detect.c        Stage 5: FFT search for the tag's ~2.13 kHz tone, present / not present
    dsp_measure.c       Stage 6: lock-in on the tone, gives phase, amplitude, SNR and weight
  Src/loc/            localization (pure C, no HAL, unit-tested on the laptop)
    ranging.c           Stage 7: phase vs. frequency across channels -> distance
    loc_track.c         Stage 8: strength vs. IMU heading -> bearing; Kalman filter on range
  Src/protocol/       formats shared with the laptop tools
    ctrlf_frame.c       command/reply frames + Manchester coding
    crc16.c             CRC-16/CCITT-FALSE
    capture.c           raw I/Q capture file format ("CTRLFCAP")
  Inc/                headers, same subfolders. Inc/protocol/ctrlf_params.h holds the
                      shared constants (channel plan, tone frequency, DSP thresholds).

tests/        laptop unit tests for dsp/, loc/, protocol/ (run tests/run_tests.sh)
tools/        laptop tools: dump captures over SWD, replay them through the DSP, plot them
captures/     raw I/Q and locate logs recorded from the board (see captures/README.md)
bench/        bench/TA-checkoff kit: prebuilt scanner + tag images, evidence logs, scripts
Drivers/, ThirdParty/, cmake/, startup_*.s, *.ld, SeniorDesign.ioc
              vendor code (ST HAL, CMSIS-DSP) and CubeMX/CMake build files: no need to read
```

## Build, flash, test

- Build: CMake preset `Debug` (STM32Cube VS Code extension). Output: `build/Debug/SeniorDesign.elf`.
- Flash: STM32CubeProgrammer / `STM32_Programmer_CLI`, or the prebuilt `bench/images/scanner-diag.bin`.
- Laptop tests: `tests/run_tests.sh` (see [tests/README.md](tests/README.md)).
- Capture/replay tools: [tools/README.md](tools/README.md). Bench procedure: [bench/README.md](bench/README.md).
