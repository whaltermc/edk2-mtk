## @file
#
#  Xiaomi 11T 5G (agate / amber, MediaTek MT6893 Dimensity 1200)
#
#  Copyright (c) 2026, edk2-mtk contributors. All rights reserved.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
#
##

[Defines]
  PLATFORM_NAME                  = agate
  PLATFORM_GUID                  = C00B34FE-9A11-487A-A98B-1801B88B1348
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010019
  OUTPUT_DIRECTORY               = Build/$(PLATFORM_NAME)
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = agatePkg/agate.fdf
  DEVICE_DXE_FV_COMPONENTS       = agatePkg/agate.fdf.inc

[PcdsFixedAtBuild.common]
  # Stock agate DRAM starts at 0x40000000 (stock kernel DTB memory node).
  # Full 8 GiB verified via /proc/iomem on rooted device (2026-12-26):
  #   0x40000000 .. 0x23FFFEFFF
  # TEE/GenieZone reservation: 0x20F000000 .. 0x23EFFFFFF (~784 MB).
  # UEFI claims the lower 2 GiB + 512 MB verified block at 0xC0000000.
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x40000000
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x80000000 # 2GB window for UEFI structures
  gArmTokenSpaceGuid.PcdCpuVectorBaseAddress|0x40C40000
  gEmbeddedTokenSpaceGuid.PcdPrePiStackBase|0x40C00000
  gEmbeddedTokenSpaceGuid.PcdPrePiStackSize|0x00040000

  # UEFI memory pool: PrePi HOB list plus the final UEFI stack, which
  # PrePiMain places at the top of this region. It stops exactly at
  # 0x47C80000, the stock LK DTB load address (tags_addr in the stock
  # boot header v2), so the DXE heap never clobbers the DTB LK loaded.
  gMediaTekTokenSpaceGuid.PcdUefiMemPoolBase|0x40C50000
  gMediaTekTokenSpaceGuid.PcdUefiMemPoolSize|0x07030000

  # Simple Framebuffer: stock agate vram is 1080x2400 at 0x7e020000
  # with vramSize 0x1be0000 (two 1080x2400x4 frames fit; three do not).
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferWidth|1080
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferHeight|2400
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferAddress|0x7e020000

  # Full controller connect in PlatformBootManagerAfterConsole so the
  # non-discoverable UFS host controller is bound before BDS runs.
  gMediaTekTokenSpaceGuid.PcdBmConnectAllAfterConsole|TRUE

[LibraryClasses]
  PlatformMemoryMapLib|agatePkg/Library/PlatformMemoryMapLib/PlatformMemoryMapLib.inf

!include Silicon/MediaTek/MT6893Pkg/MT6893.dsc