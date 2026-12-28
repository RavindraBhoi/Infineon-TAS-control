# AURIX TC397XE Native Linux Development Setup

Native Linux (Ubuntu 24.04 / 22.04 LTS) toolchain wrapper, GTK3 GUI, custom Infineon TAS/DAS flasher & utilities, and 10 TC397XE TriBoard peripheral examples.

## Contents
* **GTK3 Control App:** `tas_gui.py`
  * Start/stop `tas_server_console` and connect TAS clients (`mcd_basic_client`, etc.)
  * Import TC397 examples, open in VS Code, build with `tricore-elf-gcc`
  * Probe board via DAS/TAS, inspect/convert `.elf` → `.hex`/`.bin`, flash PFlash directly
  * Built-in serial console launcher (`picocom`)
* **Custom TAS/DAS C Utilities** (linked against `/opt/Tools/TAS/8.5.0/lib/libdas_api.so`):
  * `das_probe.c` — verify TAS server & target CHIPID
  * `das_memtest.c` — safe DSPR0 RAM read/write/verify/restore test
  * `das_flash.c` — TC397XE PFlash0..5 Intel HEX flasher (skips UCB/BMHD for safety, verifies every 32 B page)
  * `das_read.c` — read-only live SFR/memory inspector
  * `das_run.c` — release `CPU0_DBGSR.HALT`
* **Setup Scripts & Rules:**
  * `setup-linux-aurix.sh`, `install-tricore-gcc.sh`, `99-aurix-triboard.rules`
* **TC397XE Peripheral Projects (`projects/`):**
  * Basic: GPIO (`P33.11` → `P33.4`), Blinky LED, STM Interrupt, ERU External Interrupt, ASCLIN0 UART (`OK`/`OFF`)
  * Advanced: GTM TOM PWM fade, EVADC + UART, QSPI2 internal loopback, DMA (`DSPR0 → DLMU0` + UART `SLOW`/`MEDIUM`/`FAST`/`CLEAR`), Classic CAN (`MCMCAN`), and CAN-FD (`MCMCAN_FD`)

## Prerequisites (not committed)
* **Infineon TAS 8.5.0** (`/opt/Tools/TAS/8.5.0`) — download from Infineon Developer Center
* **TriCore GCC Toolchain** (`tricore-elf-gcc` 13.4.1) — from `NoMore201/tricore-gcc-toolchain`
* **Ubuntu packages:** `build-essential cmake ninja-build git python3-gi gir1.2-gtk-3.0 libusb-1.0-0-dev libftdi1-dev picocom`

## Build the TAS/DAS C Tools
```bash
for src in das_probe das_memtest das_flash das_read das_run; do
  gcc -O2 -Wall \
    -I/opt/Tools/TAS/8.5.0/include/das_api \
    -I/opt/Tools/TAS/8.5.0/include/mcd_api \
    "${src}.c" \
    -L/opt/Tools/TAS/8.5.0/lib \
    -Wl,-rpath,/opt/Tools/TAS/8.5.0/lib \
    -ldas_api -o "${src}"
done
```
