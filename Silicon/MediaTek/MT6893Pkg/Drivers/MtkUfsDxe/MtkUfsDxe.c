/** @file
  MT6893 (Xiaomi 11T "agate") UFS host controller platform support.

  Registers the UFS host controller MMIO window as a non-discoverable
  device so NonDiscoverablePciDeviceDxe fabricates a PciIo handle that
  UfsPciHcDxe binds to, and installs EDKII_UFS_HC_PLATFORM_PROTOCOL so
  UfsPassThruDxe calls back during controller initialization.

  The PreHce callback now performs the MediaTek UFS bring-up sequence
  (ported from the stock kernel DT and clock/reset definitions):
    1. Enable UFS clocks via infracfg_ao CON registers.
    2. De-assert UFS resets via infracfg_ao syscon-reset registers.
    3. Log host controller registers.

  Stock DT facts (arch/arm64/boot/dts/mediatek/mt6893.dts, ufshci node):
    compatible : "mediatek,mt8183-ufshci"
    reg        : 0x11270000 + 0x2300
    interrupts : GIC SPI 105 (0x69), level high   (unused: the edk2
                 stack polls for command completion)
    clocks     : infracfg_ao CLK_IFRAO_UFS(57), CLK_IFRAO_UNIPRO_SYSCLK(45),
                 CLK_IFRAO_UFS_MP_SAP_BCLK(46), CLK_IFRAO_AES(58)
    resets     : infracfg_ao syscon-reset: hci_rst, unipro_rst, crypto_rst
    power      : vcc-supply = <&mt_pmic_vemc_ldo_reg>, vcc-fixed-regulator
                 (VEMC LDO, always-on; LK initializes DRAM so VEMC is on)
    refclk     : mediatek,refclk_ctrl = <2> (HW mode; do not force bRefClkFreq)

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

//
// infracfg_ao (syscon at 0x10001000, 0x1000 window).
// Verified from stock mt6893.dts: infracfg_ao_clk node + ti,syscon-reset.
//
#define MTK_IFRAG_AO_BASE       0x10001000

//
// Reset control registers (verified from DT ti,reset-bits):
//   hci_rst:    assert 0x130 bit 15, deassert 0x134 bit 15
//   unipro_rst: assert 0x140 bit 7,  deassert 0x144 bit 7
//   crypto_rst: assert 0x150 bit 21, deassert 0x154 bit 21
//
#define MTK_UFS_RST_HCI_SET     (MTK_IFRAG_AO_BASE + 0x130)
#define MTK_UFS_RST_HCI_CLR     (MTK_IFRAG_AO_BASE + 0x134)
#define MTK_UFS_RST_HCI_BIT     15u
#define MTK_UFS_RST_UNIPRO_SET  (MTK_IFRAG_AO_BASE + 0x140)
#define MTK_UFS_RST_UNIPRO_CLR  (MTK_IFRAG_AO_BASE + 0x144)
#define MTK_UFS_RST_UNIPRO_BIT  7u
#define MTK_UFS_RST_CRYPTO_SET  (MTK_IFRAG_AO_BASE + 0x150)
#define MTK_UFS_RST_CRYPTO_CLR  (MTK_IFRAG_AO_BASE + 0x154)
#define MTK_UFS_RST_CRYPTO_BIT  21u

//
// Clock gate register (VERIFIED from kernel clk-mt6885.c, GATE_IFRAO3).
//
// All four UFS clocks share the IFRAO3 gate register at offset 0x0A4
// within infracfg_ao. Clear register = 0x0A8, status = 0x0AC.
// Verified against: drivers/clk/mediatek/clk-mt6885.c (used by MT6893).
//
//   CLK_IFRAO_UNIPRO_SYSCLK   (45) -> bit 11
//   CLK_IFRAO_UFS_MP_SAP_BCLK (46) -> bit 13
//   CLK_IFRAO_UFS             (57) -> bit 28
//   CLK_IFRAO_AES             (58) -> bit 29
//
#define MTK_IFRAG_AO_IFRAO3_SET  (MTK_IFRAG_AO_BASE + 0x0A4)
#define MTK_IFRAG_AO_IFRAO3_CLR  (MTK_IFRAG_AO_BASE + 0x0A8)
#define MTK_IFRAG_AO_IFRAO3_STA  (MTK_IFRAG_AO_BASE + 0x0AC)

#define MTK_UFS_CLK_UNIPRO_BIT   11u
#define MTK_UFS_CLK_MP_BIT       13u
#define MTK_UFS_CLK_BIT          28u
#define MTK_UFS_CLK_CRYPTO_BIT   29u

#define MTK_UFS_CLK_ENABLE_MASK  (                    \
    (1u << MTK_UFS_CLK_UNIPRO_BIT) |                  \
    (1u << MTK_UFS_CLK_MP_BIT) |                      \
    (1u << MTK_UFS_CLK_BIT) |                         \
    (1u << MTK_UFS_CLK_CRYPTO_BIT))

//
// UFS HCI vendor registers (from ufs-mediatek.h, offsets from HC base).
//
#define MTK_UFS_REG_REFCLK_CTRL  0x144  // Refclk request/ack handshake
#define MTK_UFS_REFCLK_REQUEST   (1u << 0)  // xoufs_req_s
#define MTK_UFS_REFCLK_ACK       (1u << 1)  // xoufs_ack_s
#define MTK_UFS_REFCLK_RELEASE   0u

//
// topckgen source mux (VERIFIED from clk-mt6885.c).
// ufs_sel: CLK_CFG_12 at 0x00D0, set 0x00D4, clr 0x00D8, lsb 16, width 3.
// Parents: tck_26m_mx9(0), mainpll_d4_d4(1), mainpll_d4_d8(2),
//          univpll_d4_d4(3), mainpll_d6_d2(4), mainpll_d5_d2(5), msdcpll_d2(6)
// Default parent (reset value) is typically mainpll_d4_d4 or univpll_d4_d4.
// We do NOT touch the mux — LK/preloader sets it. [UNVERIFIED: confirm
// the default parent gives a valid UFS refclk rate.]
//
#define MTK_TOPCKGEN_BASE        0x10000000
#define MTK_TOPCKGEN_UFS_SEL_SET (MTK_TOPCKGEN_BASE + 0x0D4)
#define MTK_TOPCKGEN_UFS_SEL_CLR (MTK_TOPCKGEN_BASE + 0x0D8)
#define MTK_TOPCKGEN_UFS_SEL_LSB 16u
#define MTK_TOPCKGEN_UFS_SEL_WIDTH 3u

//
// Delays (microseconds).
// Kernel uses: 100us reset settle, 600us HCE enable delay, 3000us refclk timeout.
// We use generous UEFI-safe values.
//
#define MTK_UFS_RESET_SETTLE_US   100
#define MTK_UFS_HCE_DELAY_US      600
#define MTK_UFS_REFCLK_TIMEOUT_US 3000

/**
  Request UFS reference clock via the HW handshake register.

  Writes REFCLK_REQUEST (bit 0) to REG_UFS_REFCLK_CTRL (HC offset 0x144)
  and polls until the ACK bit (bit 1) mirrors the request. The hardware
  (or SCP/ATF behind it) drives the refclk on. Timeout: 3 ms (kernel uses
  the same). Returns EFI_SUCCESS on ack, EFI_TIMEOUT if not acked.

  Verified from: ufs-mediatek.c ufs_mtk_setup_ref_clk().
**/
STATIC
EFI_STATUS
MtkUfsRefclkRequest (
  VOID
  )
{
  UINT32  Val;
  UINTN   Index;

  MmioWrite32 (
    MTK_UFS_MMIO_BASE + MTK_UFS_REG_REFCLK_CTRL,
    MTK_UFS_REFCLK_REQUEST
    );

  for (Index = 0; Index < MTK_UFS_REFCLK_TIMEOUT_US; Index++) {
    Val = MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_REFCLK_CTRL);
    if (((Val & MTK_UFS_REFCLK_ACK) >> 1) == (Val & MTK_UFS_REFCLK_REQUEST)) {
      return EFI_SUCCESS;
    }
    MicroSecondDelay (1);
  }

  DEBUG ((DEBUG_ERROR,
          "MtkUfs: refclk ack timeout (ctrl=0x%08x)\n",
          MmioRead32 (MTK_UFS_MMIO_BASE + MTK_UFS_REG_REFCLK_CTRL)));
  return EFI_TIMEOUT;
}

/**
  Full UFS power-on sequence: clocks, refclk, reset.

  Mirrors the stock kernel's ufshcd_hba_init + ufs_mtk_host_reset path
  (verified from clk-mt6885.c GATE_IFRAO3, ufs-mediatek.c, and the DT
  ti,syscon-reset definitions):

    1. Enable clocks: write IFRAO3 SET register (0x100010A4) with the
       four UFS clock gate bits. The MediaTek gate ops are setclr —
       writing 1s to SET enables, 1s to CLR disables; no RMW needed.
    2. Wait for clock stabilization.
    3. Refclk handshake: request via HC register 0x144, wait for ack.
    4. Assert resets (write SET regs), wait 100 us.
    5. De-assert resets in reverse order: unipro, crypto, hci
       (matches ufs_mtk_host_reset deassert order).
    6. Wait HCE enable delay (600 us).

  This is called once from the PreHce callback, before any HC register
  reads. If clocks were already enabled by a previous stage, the SET
  write is harmless (idempotent).
**/
STATIC
EFI_STATUS
MtkUfsPowerOn (
  VOID
  )
{
  EFI_STATUS  Status;
  UINT32      Sta;

  //
  // Step 1: Enable clocks via IFRAO3 SET register.
  // Bits: unipro(11), mp(13), ufs(28), crypto(29).
  //
  MmioWrite32 (MTK_IFRAG_AO_IFRAO3_SET, MTK_UFS_CLK_ENABLE_MASK);

  // Verify the gate status register shows the clocks enabled.
  Sta = MmioRead32 (MTK_IFRAG_AO_IFRAO3_STA);
  DEBUG ((DEBUG_INFO,
          "MtkUfs: IFRAO3 SET 0x%x, STA=0x%08x (expect bits 11,13,28,29 set)\n",
          MTK_UFS_CLK_ENABLE_MASK,
          Sta));

  if ((Sta & MTK_UFS_CLK_ENABLE_MASK) != MTK_UFS_CLK_ENABLE_MASK) {
    DEBUG ((DEBUG_ERROR,
            "MtkUfs: WARNING - clock gate not confirmed (STA mismatch)\n"));
  }

  //
  // Step 2: Wait for clocks to stabilize.
  //
  MicroSecondDelay (MTK_UFS_RESET_SETTLE_US * 10);  // ~1 ms

  //
  // Step 3: Refclk HW handshake.
  //
  Status = MtkUfsRefclkRequest ();
  if (EFI_ERROR (Status)) {
    // Non-fatal: the HC might still come up if refclk was left on by
    // a previous stage. Log and continue.
    DEBUG ((DEBUG_WARN,
            "MtkUfs: refclk handshake failed (%r), continuing anyway\n",
            Status));
  }

  //
  // Step 4: Assert resets (write to SET registers).
  // Order matches ufs_mtk_host_reset: hci, crypto, unipro.
  //
  MmioWrite32 (MTK_UFS_RST_HCI_SET,    1u << MTK_UFS_RST_HCI_BIT);
  MmioWrite32 (MTK_UFS_RST_CRYPTO_SET, 1u << MTK_UFS_RST_CRYPTO_BIT);
  MmioWrite32 (MTK_UFS_RST_UNIPRO_SET, 1u << MTK_UFS_RST_UNIPRO_BIT);

  MicroSecondDelay (MTK_UFS_RESET_SETTLE_US);

  //
  // Step 5: De-assert resets in reverse order: unipro, crypto, hci.
  // (Write to CLR registers — ti,syscon-reset DEASSERT_SET semantics.)
  //
  MmioWrite32 (MTK_UFS_RST_UNIPRO_CLR, 1u << MTK_UFS_RST_UNIPRO_BIT);
  MmioWrite32 (MTK_UFS_RST_CRYPTO_CLR, 1u << MTK_UFS_RST_CRYPTO_BIT);
  MmioWrite32 (MTK_UFS_RST_HCI_CLR,    1u << MTK_UFS_RST_HCI_BIT);

  DEBUG ((DEBUG_INFO, "MtkUfs: resets de-asserted (unipro->crypto->hci)\n"));

  //
  // Step 6: HCE enable delay (kernel uses 600 us after CONTROLLER_ENABLE).
  //
  MicroSecondDelay (MTK_UFS_HCE_DELAY_US);

  return EFI_SUCCESS;
}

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
    //
    // Full UFS power-on: clocks, refclk handshake, reset assert/deassert.
    // If the clock gate register is wrong the reads below will return
    // zero or hang (the AFTER line will be missing).
    //
    MtkUfsPowerOn ();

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