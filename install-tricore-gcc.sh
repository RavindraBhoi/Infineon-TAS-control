#!/usr/bin/env bash
set -euo pipefail

# Installs build dependencies and builds/installs community tricore-elf-gcc
# into ~/aurix-ws/tricore-toolchain using tricore-gcc-toolchain (NoMore201).
# Alternatively, you can download a prebuilt tarball from GitHub releases and
# extract it to ~/aurix-ws/tricore-toolchain.

INSTALL_PREFIX="${HOME}/aurix-ws/tricore-toolchain"
BUILD_DIR="${HOME}/aurix-ws/tricore-build"
NPROC="$(nproc)"

echo "=== 1. Installing GCC build dependencies ==="
sudo apt update
sudo apt install -y \
  build-essential \
  bison \
  flex \
  libgmp-dev \
  libmpc-dev \
  libmpfr-dev \
  texinfo \
  zlib1g-dev \
  libisl-dev \
  wget \
  curl \
  git

mkdir -p "${INSTALL_PREFIX}" "${BUILD_DIR}"
cd "${BUILD_DIR}"

echo "=== 2. Cloning community tricore-gcc-toolchain repo ==="
if [ ! -d "${BUILD_DIR}/tricore-gcc-toolchain" ]; then
  git clone https://github.com/NoMore201/tricore-gcc-toolchain.git
fi

echo ""
echo "Repo cloned to: ${BUILD_DIR}/tricore-gcc-toolchain"
echo "Follow the README in that directory to run its build script, targeting:"
echo "  PREFIX=${INSTALL_PREFIX}"
echo ""
echo "=== 3. Adding toolchain bin directory to ~/.bashrc ==="
EXPORT_LINE="export PATH=\"${INSTALL_PREFIX}/bin:\$PATH\""
if ! grep -qF "${INSTALL_PREFIX}/bin" "${HOME}/.bashrc"; then
  echo "" >> "${HOME}/.bashrc"
  echo "# Community TriCore GCC toolchain" >> "${HOME}/.bashrc"
  echo "${EXPORT_LINE}" >> "${HOME}/.bashrc"
  echo "Added to ~/.bashrc: ${EXPORT_LINE}"
else
  echo "Already present in ~/.bashrc."
fi

echo ""
echo "After installing/building, reload your shell and verify:"
echo "  source ~/.bashrc"
echo "  tricore-elf-gcc --version"
