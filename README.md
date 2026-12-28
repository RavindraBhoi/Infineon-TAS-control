# Infineon TAS Control — AURIX TC397XE Native Linux Setup

Native Linux (Ubuntu 24.04 / 22.04 LTS) toolchain wrapper, GTK3 control GUI, custom Infineon TAS/DAS flasher & utilities, and 10 TC397XE TriBoard peripheral examples.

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
  * **Basic:** GPIO (`P33.11` → `P33.4`), Blinky LED, STM Interrupt, ERU External Interrupt, ASCLIN0 UART (`OK`/`OFF`)
  * **Advanced:** GTM TOM PWM fade, EVADC + UART, QSPI2 internal loopback, DMA (`DSPR0 → DLMU0` + UART `SLOW`/`MEDIUM`/`FAST`/`CLEAR`), Classic CAN (`MCMCAN`), and CAN-FD (`MCMCAN_FD`)

---

## Getting Started

### 1. Install Prerequisites
1. **Ubuntu packages:**
   ```bash
   sudo apt update
   sudo apt install -y build-essential cmake ninja-build git \
     python3 python3-pip python3-gi gir1.2-gtk-3.0 \
     libusb-1.0-0-dev libftdi1-dev picocom minicom udev
   ```
2. **Infineon TAS 8.5.0** — Download the `.deb` installer from Infineon Developer Center and install it:
   ```bash
   sudo dpkg -i TAS_8.5.0_linux_x64.deb || sudo apt-get install -f -y
   ```
3. **TriCore GCC Toolchain (`tricore-elf-gcc` 13.4.1):**
   * **Ubuntu 24.04 LTS:** Download the prebuilt Linux tarball from [`NoMore201/tricore-gcc-toolchain` Releases](https://github.com/NoMore201/tricore-gcc-toolchain/releases) and extract to `~/aurix-ws/tricore-toolchain/`.
   * **Ubuntu 22.04 LTS:** Build from source against system glibc 2.35 using `./install-tricore-gcc.sh` (see `docs/building.md` in the cloned repo).

### 2. Clone this Repository
```bash
git clone git@github.com:RavindraBhoi/Infineon-TAS-control.git ~/aurix-ws
cd ~/aurix-ws
```

### 3. Configure USB / Serial Permissions (udev)
```bash
sudo cp 99-aurix-triboard.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
sudo usermod -aG dialout,plugdev "$USER"
```
Log out and back in so the group changes take effect.

### 4. Add Tools to `PATH`
Add these lines to `~/.bashrc` (adjust the GCC folder name if needed), then run `source ~/.bashrc`:
```bash
export PATH="$HOME/aurix-ws/tricore-toolchain/tricore-gcc-13.4.1-linux/bin:$PATH"
export PATH="/opt/Tools/TAS/8.5.0/bin:$PATH"
```

### 5. Build the Custom TAS/DAS C Tools
```bash
cd ~/aurix-ws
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

### 6. Launch the Control App
```bash
~/aurix-ws/tas_gui.py
```
1. Plug in your **AURIX TC3x7 TriBoard** and click **Check Board USB** (expects vendor `058b`).
2. Click **Start Server** to launch `tas_server_console`.
3. Click **Probe Board (DAS)** to verify communication with the TC397XE (`id0=0x20205083`).

### 7. Build & Flash a Project
**Via GUI:**
1. Click **Import Example** (or select a project in `~/aurix-ws/projects/`), edit in VS Code, and click **Build**.
2. Select the generated `.elf` (or `.hex`) in the **ELF** picker and click **Flash Board**.
3. Manually reset/power-cycle the TriBoard to run the new firmware.

**Via CLI:**
```bash
cd ~/aurix-ws/projects/Blinky_LED_1_KIT_TC397_TFT
make -j$(nproc)
~/aurix-ws/das_flash --dry-run build/Blinky_LED_1_KIT_TC397_TFT.hex
~/aurix-ws/das_flash --flash build/Blinky_LED_1_KIT_TC397_TFT.hex
```

### 8. Serial Monitor (for UART / ADC / DMA examples)
In **Infineon TAS Control**, pick `/dev/ttyUSB0` @ `115200` and click **Open Serial Console**, or run:
```bash
picocom -b 115200 /dev/ttyUSB0
```
