#!/bin/bash
set -e
cd ~/edk2-mtk

# Set edk2 environment explicitly (edksetup.sh doesn't always export)
export WORKSPACE="$HOME/edk2-mtk"
export PACKAGES_PATH="$HOME/edk2-mtk/Platform/Xiaomi:$HOME/edk2-mtk/Common/edk2:$HOME/edk2-mtk/Common/edk2-platforms:$HOME/edk2-mtk/Silicon/MediaTek"
export EDK_TOOLS_PATH="$HOME/edk2-mtk/Common/edk2/BaseTools"
export CONF_PATH="$EDK_TOOLS_PATH/Conf"
export PYTHONPATH="$EDK_TOOLS_PATH/Source/Python:$EDK_TOOLS_PATH/Source/Python/wsrep:$PYTHONPATH"
export PATH="$EDK_TOOLS_PATH/BinWrappers/PosixLike:$EDK_TOOLS_PATH/Source/Python/wsrep/PosixLike:$PATH"

# Ensure llvm-objcopy is used (system objcopy doesn't know elf64-littleaarch64)
mkdir -p ~/bin
ln -sf /usr/bin/llvm-objcopy ~/bin/objcopy
export PATH="$HOME/bin:$PATH"

echo "=== Starting agate build ==="
echo "WORKSPACE=$WORKSPACE"
echo "PACKAGES_PATH=$PACKAGES_PATH"
echo "build command: $(which build)"

# FD_BASE/FD_SIZE are normally set by PlatformBuild.py stuart wrapper
GIT_VER=$(git describe --tags --always 2>/dev/null || echo "Unknown")
build -p agatePkg/agate.dsc -b RELEASE -t CLANG38 -a AARCH64 \
  -D FD_BASE=0x50000000 \
  -D FD_SIZE=0x00700000 \
  -D BUILDID_STRING=agate \
  -D FIRMWARE_VER=$GIT_VER
