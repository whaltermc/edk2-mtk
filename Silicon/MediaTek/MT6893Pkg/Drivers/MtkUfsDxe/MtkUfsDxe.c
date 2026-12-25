/** @file
  MT6893 (Xiaomi 11T "agate") UFS host controller platform support.

  Registers the UFS host controller MMIO window as a non-discoverable
  device so NonDiscoverablePciDeviceDxe fabricates a PciIo handle that
  UfsPciHcDxe binds to, and installs EDKII_UFS_HC_PLATFORM_PROTOCOL so
  UfsPassThruDxe calls back during controller initialization. The
  callback logs host controller registers at every phase; per the
  bring-up plan, PreHce prints a line immediately before and after the
  first register read so a hang on a gated clock is visible in the log.

  No clock/reset programming is performed yet. Nothing before this
  payload enables the UFS clock tree (LK does not; the stock kernel
  does), so the first reads are expected to return zeros or hang until
  the MediaTek init steps are ported into the callback. Stock DT facts
  for that step (arch/arm64/boot/dts/mediatek/mt6893.dts, ufshci node):
    compatible : "mediatek,mt8183-ufshci"
    reg        : 0x11270000 + 0x2300
    interrupts : GIC SPI 105 (0x69), level high   (unused: the edk2
                 stack polls for command completion)
    clocks     : infracfg_ao ufs-clk / ufs-unipro-clk / ufs-mp-clk /
                 ufs-crypto-clk (CLK_IFRAO_UFS, CLK_IFRAO_UFS_MP_SAP_BCLK)
    resets     : infracfg hci_rst(0), unipro_rst(1), crypto_rst(2)
    power      : VUFS (PMIC ldo_vufs / ext_buck_vufs12), refclk_ctrl = 2

  Copyright (c) 2026, edk2-mtk contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/NonDiscoverableDeviceRegistrationLib.h>

#include <Protocol/UfsHostControllerPlatform.h>

//
// Stock agate DT: ufshci@11270000 { reg = <0x11270000 0x2300>; }
// The window is already covered by the platform memory map's Periphs
// device region (0x0..0x20000000), so no extra map entry is needed.
//
#define MTK_UFS_MMIO_BASE  0x11270000
#define MTK_UFS_MMIO_SIZE  0x2300

//
// Host controller register offsets/labels per the agate UFS bring-up plan.
//
#define MTK_UFS_REG_CAP         0x00  // Capabilities
#define MTK_UFS_REG_VERSION     0x08  // Version
#define MTK_UFS_REG_STATUS      0x30  // Status
#define MTK_UFS_REG_HOST_ENABLE 0x34  // Host enable
#define MTK_UFS_REG_PHY_ERR     0x38  // PHY adapter errors

STATIC
CONST CHAR8 *
MtkUfsPhaseName (
  IN EDKII_UFS_HC_PLATFORM_CALLBACK_PHASE  Phase
  )
{
  switch (Phase) {
    case EdkiiUfsHcPreHce:          return "PreHce";
    case EdkiiUfsHcPostHce:         return "PostHce";
    case EdkiiUfsHcPreLinkStartup:  return "PreLinkStartup";
    case EdkiiUfsHcPostLinkStartup: return "PostLinkStartup";
    default:                        return "Unknown";
  }
}

/**
  Platform callback invoked by UfsPassThruDxe during controller init.

  Logs the five host controller registers from the bring-up plan. In
  PreHce the first read (Capabilities) is bracketed by BEFORE/AFTER log
  lines: if the UFS clock is gated the read can hang the bus, and the
  missing AFTER line makes that diagnosable from the serial log alone.

  Logging must never fail initialization, so EFI_SUCCESS is always
  returned.

  @retval EFI_SUCCESS  Always.
**/
STATIC
EFI_STATUS
EFIAPI
MtkUfsHcPlatformCallback (
  IN     EFI_HANDLE                            ControllerHandle,
  IN     EDKII_UFS_HC_PLATFORM_CALLBACK_PHASE  CallbackPhase,
  IN OUT VOID                                  *CallbackData
  )
{
  CONST CHAR8  *PhaseName;

  PhaseName = MtkUfsPhaseName (CallbackPhase);

  if (CallbackPhase == EdkiiUfsHcPreHce) {
    DEBUG ((DEBUG_INFO,
            "MtkUfs[%a]: BEFORE first register read @0x%x (Capabilities); "
            "a missing AFTER line means the read hung (gated clock?)\n",
            PhaseName,
            MTK_UFS_MMIO_BASE + MTK_UFS_REG_CAP));

    DEBUG ((DEBUG_INFO,
            "MtkUfs[%a]: AFTER first register read: Capabilities = 0x%08x\n",
            PhaseName,
            MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_CAP)));

    DEBUG ((DEBUG_INFO,
            "MtkUfs[%a]: Version = 0x%08x Status = 0x%08x HostEnable = 0x%08x PhyAdapterErr = 0x%08x\n",
            PhaseName,
            MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_VERSION),
            MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_STATUS),
            MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_HOST_ENABLE),
            MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_PHY_ERR)));

    return EFI_SUCCESS;
  }

  DEBUG ((DEBUG_INFO,
          "MtkUfs[%a]: Capabilities = 0x%08x Version = 0x%08x Status = 0x%08x HostEnable = 0x%08x PhyAdapterErr = 0x%08x\n",
          PhaseName,
          MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_CAP),
          MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_VERSION),
          MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_STATUS),
          MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_HOST_ENABLE),
          MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_PHY_ERR)));

  return EFI_SUCCESS;
}

STATIC
EDKII_UFS_HC_PLATFORM_PROTOCOL gMtkUfsHcPlatformProtocol = {
  EDKII_UFS_HC_PLATFORM_PROTOCOL_VERSION,
  NULL,                          // OverrideHcInfo: NULL-checked by UfsPassThruDxe
  MtkUfsHcPlatformCallback,
  EdkiiUfsCardRefClkFreqObsolete  // leave the factory bRefClkFreq attribute alone
};

/**
  Entry point: install the platform protocol, then register the
  non-discoverable UFS host controller.

  @param IN EFI_HANDLE        ImageHandle
  @param IN EFI_SYSTEM_TABLE  *SystemTable

  @retval EFI_SUCCESS  The controller was registered.
**/
EFI_STATUS
EFIAPI
MtkUfsDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  //
  // Install the platform protocol BEFORE registering the device:
  // UfsPassThruDxe locates it during its Start(), which the registration
  // below can trigger through the connect cycle.
  //
  Status = gBS->InstallMultipleProtocolInterfaces (
                  &ImageHandle,
                  &gEdkiiUfsHcPlatformProtocolGuid,
                  &gMtkUfsHcPlatformProtocol,
                  NULL);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "MtkUfsDxe: failed to install platform protocol: %r\n", Status));
    return Status;
  }

  //
  // Register the controller MMIO window (stock DT: ufshci@11270000,
  // reg = 0x11270000 + 0x2300) as a non-discoverable UFS device. The
  // registration library reads the resources with va_arg (UINTN), so the
  // literals are cast explicitly.
  //
  Status = RegisterNonDiscoverableMmioDevice (
             NonDiscoverableDeviceTypeUfs,
             NonDiscoverableDeviceDmaTypeNonCoherent,
             NULL,
             NULL,
             1,
             (UINTN)MTK_UFS_MMIO_BASE,
             (UINTN)MTK_UFS_MMIO_SIZE);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "MtkUfsDxe: failed to register UFS device: %r\n", Status));
    return Status;
  }

  DEBUG ((DEBUG_INFO, "MtkUfsDxe: registered UFS HC MMIO 0x%x + 0x%x\n", MTK_UFS_MMIO_BASE, MTK_UFS_MMIO_SIZE));

  return EFI_SUCCESS;
}