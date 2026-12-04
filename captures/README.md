# Board captures

Raw data read off the scanner over SWD with `tools/capture_dump.sh` (Nov 27 – Dec 3, 2026).

- `CTRLFCAP` files (most of them): raw I/Q blocks, format in `Core/Inc/protocol/capture.h`.
  Open with `build/host-tests/ctrlf_replay <file>` or `python3 tools/plot_capture.py <file>`.
- `CTRLFLOC` file (`locate_tagmove.bin`): live direction-finding log,
  format in `Core/Inc/app/locate.h`. Plot with `python3 tools/plot_locate.py <file>`.
- `locate1.bin` has no header (starts with zeros): probably dumped before a locate run was logged.

Names describe the bench condition, e.g. `tag_on` / `tag_off`, `sweep_30cm` / `sweep_100cm`,
`*_rf_off` (no carrier), `a_all_off` → `d_tx_20` (RF chain switched on step by step).
