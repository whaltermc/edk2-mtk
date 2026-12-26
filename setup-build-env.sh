#!/bin/bash
# setup-build-env.sh — one-time build environment setup for agate UEFI port
# Run inside WSL Ubuntu: bash setup-build-env.sh
set -euo pipefail

echo "=== agate UEFI build environment setup ==="

# 1. System packages
echo "[1/5] Installing system packages..."
sudo apt-get update
sudo apt-get install -y \
    build-essential \
    uuid-dev \
    nasm \
    git \
    python3 \
    python3-pip \
    python3-venv \
    python3-setuptools \
    gcc-aarch64-linux-gnu \
    clang \
    lld \
    wget \
    curl \
    device-tree-compiler \
    u-boot-tools

# 2. edk2toolext (stuart build system)
echo "[2/5] Installing edk2toolext..."
pip3 install --break-system-packages edk2toolext 2>/dev/null || \
pip3 install edk2toolext

# 3. Verify toolchains
echo "[3/5] Verifying toolchains..."
echo -n "  gcc-aarch64-linux-gnu: "
aarch64-linux-gnu-gcc --version | head -1
echo -n "  clang: "
clang --version | head -1
echo -n "  python3: "
python3 --version
echo -n "  dtc: "
dtc --version

# 4. Clone/verify submodules
echo "[4/5] Checking git submodules..."
cd "$(dirname "$0")"
git submodule update --init --recursive

# 5. Run edk2 setup (creates .env, installs BaseTools deps)
echo "[5/5] Running edk2 platform setup..."
python3 Platform/Xiaomi/agatePkg/PlatformBuild.py --setup

echo ""
echo "=== Setup complete ==="
echo "Build with:  python3 Platform/Xiaomi/agatePkg/PlatformBuild.py TARGET=RELEASE"
echo "Or:          ./build.sh -t RELEASE Xiaomi/agatePkg"