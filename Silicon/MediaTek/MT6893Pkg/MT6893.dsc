## @file
#
#  Copyright (c) 2011-2015, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2016, Intel Corporation. All rights reserved.
#  Copyright (c) 2018 - 2019, Bingxing Wang. All rights reserved.
#  Copyright (c) 2022, Xilin Wu. All rights reserved.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
#
##

################################################################################
#
# Defines Section - statements that will be processed to create a Makefile.
#
################################################################################

[Defines]
  SOC_PLATFORM            = mt6893
  USE_PHYSICAL_TIMER      = TRUE
  HAS_BROKEN_TIMER        = TRUE

!include MediaTekPkg/MediaTekCommonDsc.inc

[PcdsFixedAtBuild.common]
  # MT6893 base DT: arch timer 13MHz, PPI 13/14/11/10 -> INTID 29/30/27/26.
  gArmTokenSpaceGuid.PcdArmArchTimerFreqInHz|13000000
  gArmTokenSpaceGuid.PcdArmArchTimerSecIntrNum|29
  gArmTokenSpaceGuid.PcdArmArchTimerIntrNum|30
  gArmTokenSpaceGuid.PcdArmArchTimerVirtIntrNum|27
  gArmTokenSpaceGuid.PcdArmArchTimerHypIntrNum|26
  # MT6893 base DT: GICv3 distributor 0x0c000000, redistributor 0x0c040000.
  gArmTokenSpaceGuid.PcdGicDistributorBase|0x0c000000
  gArmTokenSpaceGuid.PcdGicRedistributorsBase|0x0c040000
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiDefaultOemRevision|0x00000850

  # Stock agate vramSize is 0x1be0000. With 1080x2400x4 two frames fit;
  # three frames do not. SimpleFbDxe now clears exactly this many frames.
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferLayers|2
  gMediaTekTokenSpaceGuid.PcdWatchdogWorkingTimer|0

  gArmPlatformTokenSpaceGuid.PcdCoreCount|8
  # Base DT cpu-map has three clusters (4x A55, 3x A78, 1x A78).
  # PcdClusterCount does not appear to be consumed by the current CpuDxe; verify on hardware.
  gArmPlatformTokenSpaceGuid.PcdClusterCount|3

[LibraryClasses.common]
  KeypadDeviceImplLib|MT6893Pkg/Library/KeypadDeviceImplLib/KeypadDeviceImplLib.inf
  PlatformPeiLib|MT6893Pkg/Library/PlatformPeiLib/PlatformPeiLib.inf
  PlatformPrePiLib|MT6893Pkg/Library/PlatformPrePiLib/PlatformPrePiLib.inf
  MtkGpioImplLib|MT6893Pkg/Library/MtkGpioImplLib/MtkGpioImplLib.inf
  PmicWrapperImplLib|MT6893Pkg/Library/PmicWrapperImplLib/PmicWrapperImplLib.inf
  RealTimeClockLib|MediaTekPkg/Library/MT6358RtcLib/MT6358RtcLib.inf

[Components.common]
  MediaTekPkg/Drivers/MtkGpioDxe/MtkGpioDxe.inf
  MT6893Pkg/Drivers/MT6359PmicDxe/MT6359PmicDxe.inf

  # UFS bring-up chain (read-only policy enforced in the UfsPassThruDxe
  # copy under MT6893Pkg/Drivers; the pristine MdeModulePkg module is
  # not referenced by this SoC).
  MT6893Pkg/Drivers/MtkUfsDxe/MtkUfsDxe.inf
  MT6893Pkg/Drivers/UfsPassThruDxe/UfsPassThruDxe.inf
  MdeModulePkg/Bus/Pci/NonDiscoverablePciDeviceDxe/NonDiscoverablePciDeviceDxe.inf
  MdeModulePkg/Bus/Pci/UfsPciHcDxe/UfsPciHcDxe.inf

  EmbeddedPkg/RealTimeClockRuntimeDxe/RealTimeClockRuntimeDxe.inf {
    <LibraryClasses>
      RealTimeClockLib|MediaTekPkg/Library/MT6358RtcLib/MT6358RtcLib.inf
  }
