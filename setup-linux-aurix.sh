#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "=== 1. Installing Linux prerequisites for AURIX development ==="
sudo apt update
sudo apt install -y \
  build-essential \
  cmake \
  ninja-build \
  git \
  python3 \
  python3-pip \
  libusb-1.0-0 \
  libusb-1.0-0-dev \
  libftdi1-2 \
  libftdi1-dev \
  picocom \
  minicom \
  udev

echo "=== 2. Installing udev rules for AURIX TC3x7 TriBoard ==="
sudo cp "${SCRIPT_DIR}/99-aurix-triboard.rules" /etc/udev/rules.d/99-aurix-triboard.rules
sudo udevadm control --reload-rules
sudo udevadm trigger

echo "=== 3. Adding ${USER} to dialout and plugdev groups ==="
sudo usermod -aG dialout,plugdev "${USER}"

echo "=== 4. Cloning Infineon AURIX_code_examples (TC397XE / TC3xx) ==="
if [ ! -d "${SCRIPT_DIR}/AURIX_code_examples" ]; then
  git clone --depth 1 https://github.com/Infineon/AURIX_code_examples.git "${SCRIPT_DIR}/AURIX_code_examples"
else
  echo "AURIX_code_examples already exists, skipping clone."
fi

echo ""
echo "Done! Next steps:"
echo "  1. Log out and back in so dialout/plugdev group permissions apply."
echo "  2. Install a Linux TriCore toolchain (HighTec TriCore Toolchain, TASKING, or community tricore-elf-gcc)."
echo "  3. Install Infineon DAS for Linux (from Infineon Developer Center) to flash/debug the TC3x7 TriBoard."
echo "  4. Plug in the TriBoard and verify with: lsusb | grep -iE 'infineon|058b|ftdi|0403'"
