# agate (Xiaomi 11T 5G / MT6893) UEFI porting guide

Status: **source-complete first bring-up port, never built or booted.**
Everything below was derived from the stock firmware (OTA `boot.img`,
decompiled DT/DTBO), the Xiaomi `agate-u-oss` kernel sources, and the
`kemi579/hakios-amber` research repo (same device, root available).
Values that could not be verified are marked **[UNVERIFIED]** with the
method to verify them.

---

## 1. Device facts

| Item | Value | Source |
|---|---|---|
| Device / codename | Xiaomi 11T 5G, `agate` (product `amber` in OTA props) | `prop.default` in stock ramdisk |
| SoC | MediaTek MT6893 (Dimensity 1200), 8 cores: 4x A55 + 4x A78 | stock `base.dts` cpu-map |
| DRAM | 8 GiB total, starts `0x40000000`; stock DTB describes `0x40000000 + 0x3e605000` | stock `base.dts` memory node; hakios NOTES |
| Conservative DRAM window | `0x40000000..0xC0000000` (first 2 GiB) | hakios `mblock_analysis.md` |
| GICv3 | GICD `0x0c000000`, GICR `0x0c040000` | stock DT, hakios NOTES |
| UART0 | `0x11002000` (matches shared `UartSerialPortLib`) | stock DT, hakios NOTES |
| Arch timer | 13 MHz, PPI 13/14/11/10 → INTID 29/30/27/26 | stock DT (`base.dts`) |
| PSCI | `arm,psci-1.0` via SMC | stock DT |
| Peripherals | highest register `0x1f02dfff`; nothing mapped in `0x20000000..0x3fffffff` | stock DT reg scan |
| PMIC | MT6359; PWRAP base `0x10026000`, non-arbitrated (no SWINF) | agate-u-oss `pwrap_hal.h/c` |
| GPIO | base `0x10005000`, 220 pins (0..219) | stock DT pinctrl `gpio-ranges` |
| Keypad | base `0x10010000`; `KP_MEM1` +0x04, `KP_EN` +0x24; vol-up bit0, vol-down bit1 (active low, 16-bit access); power key = PMIC `TOPSTATUS`(0x2A) bit1 | agate-u-oss `hal_kpd.c`, DTBO keypad fragment |
| MT6359 RTC | TC_SEC/MIN/HOU/DOM/DOW/MTH/YEA = `0x592..0x59E`, masks 0x3F/0x3F/0x1F/0x1F/0x0F/0x7F | agate-u-oss `upmu_hw.h`, `rtc-mt6358.c` |
| Framebuffer | `0x7e020000`, vramSize `0x1be0000`, 1080x2400x4 (2 layers fit, 3 do not) | stock DTBO |
| Watchdog | `0x10007000` (kicked by `WatchDogDxe`, disabled in PrePi) | shared code + DT |
| InfoBlk | `0x5FFFF000` published by `PlatformPeiLib` (HOB only, MTK convention) | shared `PlatformPeiLib.c` |

### Stock boot image (header v2) — verified by parsing `boot.img`

| Field | Offset | Value |
|---|---|---|
| magic | 0x00 | `ANDROID!` |
| kernel_size / addr | 0x08 / 0x0C | 0xCC1F41 / `0x40080000` |
| ramdisk_size / addr | 0x10 / 0x14 | 0x14E43FC / `0x51100000` |
| tags (DTBO) addr | 0x20 | `0x47c80000` |
| page_size / header_version | 0x24 / 0x28 | 2048 / 2 |
| component SHA1 | 0x240 | SHA1(kernel,ramdisk,second,rdo,dtb) |
| rdo_size / dtb_size | 0x660 / 0x670 | 0 / 0x33509 |
| cmdline | 0x40 | `bootopt=64S3,32N2,64N2 buildvariant=user` |
| kernel payload | — | gzip (`1f 8b`); LK gunzips to `0x40080000` and enters there (proven by hakios `chainboot.py` on this device) |
| dtb slot | — | Android DTBO table, magic `0xd7b7ab1e` |

---

## 2. What the port contains

```
Silicon/MediaTek/MT6893Pkg/            SoC package (mirrors MT6789Pkg)
  MT6893.dsc                           timer/GIC PCDs, lib mapping, components
  Drivers/MT6359PmicDxe/               installs the shared MT6358_PMIC protocol
                                       with MT6359 offsets; RTC read w/ seconds
                                       rollover retry; regulator stubs (unverified)
  Drivers/MtkUfsDxe/                   registers the UFS HC MMIO window
                                       (0x11270000+0x2300) as a non-discoverable
                                       device + platform-protocol register logging
  Drivers/UfsPassThruDxe/              write-protected copy of the MdeModulePkg
                                       UFS pass-thru driver (see section 11)
  Library/MtkGpioImplLib/              base 0x10005000, MaxPin 219, empty IOCFG
                                       tables (count 0) -> safe refusals
  Library/PmicWrapperImplLib/          0x10026000, INIT_DONE2/WACS2 regs, ArbCap=FALSE
  Library/KeypadDeviceImplLib/         KP matrix vol keys + PMIC power key,
                                       lazy PMIC locate (no gBS in constructor)
  Library/PlatformPeiLib/              copied from MT6789 (InfoBlk HOB etc.)
  Library/PlatformPrePiLib/            copied from MT6789 (empty PlatformInitialize)

Platform/Xiaomi/agatePkg/              board package (mirrors emeraldPkg)
  agate.dsc                            memory PCDs, FB PCDs, includes MT6893.dsc
  agate.fdf / Apriori.fdf.inc          FD at 0x50000000, MT6359PmicDxe replaces
                                       MT6358PmicDxe, apriori orders PMIC before RTC
  agate.fdf.inc / agate.inc            empty device-specific placeholders
  PlatformBuild.py                     stuart builder; post-build: BootShim ->
                                       shimmed FD -> gzip -> boot.img
  make_agate_boot_img.py               header-v2 packer (chainboot.py-style,
                                       proven on this device by hakios)
  Library/PlatformMemoryMapLib/        2 GiB conservative map, see below
  Blob/                                place agate-boot-stock.img here
```

Shared-file changes (apply to all MTK platforms, all safety-only):

- `MtkGpio.h` / `MtkGpioDxe.c`: `MTK_GPIO_PLATFORM_INFO` gained
  `DrvTableCount/RTableCount/PupdTableCount`; lookups are bounds-checked
  and refuse unknown pins instead of reading past the tables.
- `SimpleFbDxe.c`: clear loop fixed to `i < MipiFrameBufferLayers`
  (was `<=`, one layer too many).
- `MT6765Pkg/MT6789Pkg/MT8183Pkg MtkGpioImplLib.c`: table counts set
  (MT6789: 6; MT6765/MT8183: 0 with `[1] = {{0}}` arrays).
- `build.sh`: `make -C Bootshim` -> `make -C BootShim` (case bug, broke
  `--clean` on Linux).

### agate memory map (PlatformMemoryMapLib)

```
Periphs      0x00000000  0x20000000   device, uncached
DDR1         0x40000000  0x00C00000   conv
UEFI Stack   0x40C00000  0x00040000   PcdPrePiStackBase (initial asm stack)
CPU Vectors  0x40C40000  0x00010000   PcdCpuVectorBaseAddress
DXE Heap     0x40C50000  0x07030000   PcdUefiMemPool; stops at stock DTB
Stock DTB    0x47C80000  0x00200000   reserved [UNVERIFIED size]
DDR2         0x47E80000  0x08180000   conv
UEFI FD      0x50000000  0x00A00000   PcdFdBaseAddress (FD_SIZE 0x700000)
DDR3         0x50A00000  0x0F55F000   conv
InfoBlk      0x5FFFF000  0x00001000   reserved (PlatformPeiLib HOB target)
DDR4         0x60000000  0x1E020000   conv
Framebuffer  0x7E020000  0x01BE0000   reserved, WT/XN (stock vramSize)
DDR5         0x7FC00000  0x40400000   conv  -> ends 0xC0000000
```

Rationale:

- UEFI heap stops at `0x47C80000` so DXE never clobbers the DTB LK loads
  at `tags_addr` before jumping to us.
- The stock ramdisk (`0x51100000`, ~21 MiB) is inside DDR3 (conv). LK
  loads it before UEFI starts; DXE may allocate over it. Harmless for
  UEFI-only use; revisit if you ever chainload Android.
- `0xC0000000..0x240000000` (~6 GiB) is excluded: TEE/SCP/SSPM and
  other reservations live there and can only be enumerated by parsing
  `mblock_info`. **[UNVERIFIED]**

Boot flow: LK gunzips our kernel component to `0x40080000` and enters
`BootShim.bin` (fake ARM64 header, magic at 0x38, `EDK2-MTK` stamp at
0x40), which copies the 7 MiB FD to `0x50000000` and jumps. PrePi sets
the UEFI stack at the top of the `0x40C50000` pool, builds HOBs, maps
the memory table, and hands off to DXE.

---

## 3. [UNVERIFIED] values and how to verify them

| # | Value | Verification method |
|---|---|---|
| 1 | ~~Full 8 GiB map above `0xC0000000`~~ | **VERIFIED** via `/proc/iomem` on rooted device (2026-12-26). Full DRAM 0x40000000..0x23FFFEFFF. TEE/GenieZone: 0x20F000000..0x23EFFFFFF (~784 MB). Added 512 MB block at 0xC0000000..0xDFFFFFFF to memory map. See `iomem-agate.txt`. |
| 2 | ~~Merged DTB size at `0x47c80000`~~ | **VERIFIED**: runtime DTB = 298,565 B (291 KB). Stock base DTB = 210,121 B, overlay = 82,135 B. 2 MiB reservation has 7× headroom. |
| 3 | ~~`0x50000000` free for the FD~~ | **VERIFIED**: `/proc/iomem` shows 0x50000000 region as System RAM (no reservation). LK does not keep runtime data there. |
| 4 | LK tolerance of our header-v2 kernel (no AVB footer, stock ramdisk/DTBO kept) | hakios `chainboot.py` proves LK gunzips+enters custom kernels on this device with the same header handling. Unsigned boot on unlocked BL: expected to work (Magisk-style flows do), but **[UNVERIFIED]** for a pure UEFI payload. Fallback: flash with `fastboot --disable-verity --disable-verification flash vbmeta vbmeta.img` using the stock vbmeta. |
| 5 | `PcdClusterCount=3` | PCD appears unused by the current CpuDxe; grep the toolchain's ArmPkg if it ever matters. Cosmetic. |
| 6 | MT6359 regulator register map | Only needed if you later want voltage control; dump from agate-u-oss `mt6359p.dtsi` + `upmu_hw.h` MT6359 regulator defines, or from a rooted `/d` debugfs dump. Currently stubbed (never writes hardware). |
| 7 | ~~Panel/DSI state after LK~~ | **PARTIALLY VERIFIED**: `/sys/class/graphics/fb0` reports stride=4352 (1088×4), bits_per_pixel=32. LK initializes the panel (stride/bpp confirm 1088-pixel-wide framebuffer at 32bpp). UEFI GOP should work if LK leaves the panel on. Full verification needs first UEFI boot. |
| 8 | Keypad `KP_EN` write semantics | `MmioWrite16(KP_EN, 1)` mirrors `mt_reg_sync_writew(enable, KP_EN)` in `hal_kpd.c`; verify volume keys in shell once booted. [Still UNVERIFIED — needs UEFI boot] |

---

## 4. Prerequisites (build host)

- Linux, `python3` + pip (`edk2toolext` is pulled by `--setup`),
  `git`, `make`,
- **CLANG38** or GCC49+ aarch64 toolchain for edk2 BaseTools,
- **`aarch64-linux-gnu-gcc`** (for `BootShim/BootShim.S`),
- `Common/edk2` submodule initialized (`git submodule update --init`).

> Note: this workspace currently has no compiler toolchain installed;
> nothing here has been compile-tested. Expect first-build fixups.

## 5. Extract the stock boot.img

Option A — fastboot firmware tgz (easiest): download the agate
(`agate` global/EEA) fastboot tool for the device's firmware branch
(e.g. `V816.0.17.0.UKWMIXM`), unpack, take `images/boot.img`:

```sh
tar xf agate-global-fastboot-*.tgz
cp images/boot.img Platform/Xiaomi/agatePkg/Blob/agate-boot-stock.img
```

Option B — from an OTA `payload.bin`:

```sh
payload-dumper-go -p boot,dtbo,vbmeta update.bin
cp boot.img Platform/Xiaomi/agatePkg/Blob/agate-boot-stock.img
```

Option C — from a rooted device:

```sh
adb shell 'su -c "dd if=/dev/block/by-name/boot of=/sdcard/boot.img"'
adb pull /sdcard/boot.img Platform/Xiaomi/agatePkg/Blob/agate-boot-stock.img
```

Sanity-check the header (should show `ANDROID!`, kernel addr `40080000`,
page `0800`, version `0002`):

```sh
xxd -l 64 Platform/Xiaomi/agatePkg/Blob/agate-boot-stock.img
```

## 6. Build

```sh
cd ~/edk2-mtk

# one-time: submodules + edk2toolext env
./build.sh -s -t RELEASE Xiaomi/agatePkg

# build (DEBUG prints to framebuffer serial; RELEASE to UART0)
./build.sh -t RELEASE Xiaomi/agatePkg
```

Or directly:

```sh
python3 Platform/Xiaomi/agatePkg/PlatformBuild.py --setup
python3 Platform/Xiaomi/agatePkg/PlatformBuild.py --update
python3 Platform/Xiaomi/agatePkg/PlatformBuild.py TARGET=RELEASE
```

Outputs:

```
Build/agate/RELEASE_CLANG38/FV/AGATE_UEFI.fd            # raw FD (7 MiB)
Build/agate/RELEASE_CLANG38/FV/AGATE_UEFI.fd.shimmed    # BootShim + FD
Build/agate/RELEASE_CLANG38/FV/AGATE_UEFI.fd.shimmed.gz # kernel component
Build/boot-agate.img                                    # if stock boot.img present
```

If `Blob/agate-boot-stock.img` is missing, the build still succeeds and
only skips `boot.img` (warning). Manual packaging:

```sh
python3 Platform/Xiaomi/agatePkg/make_agate_boot_img.py \
  Platform/Xiaomi/agatePkg/Blob/agate-boot-stock.img \
  Build/agate/RELEASE_CLANG38/FV/AGATE_UEFI.fd.shimmed.gz \
  Build/boot-agate.img
```

The packer keeps the stock header/ramdisk/second/RDO/DTBO byte-for-byte,
substitutes the kernel, and recomputes `kernel_size` + the SHA1 block at
0x240 (same algorithm hakios' `chainboot.py` uses on this device).
`--strip-ramdisk` exists but is experimental **[UNVERIFIED]**.

## 7. Flash (unlocked bootloader required)

```sh
# backup first (rooted device or OTA copy)
adb shell 'su -c "dd if=/dev/block/by-name/boot of=/sdcard/boot-backup.img"'
adb pull /sdcard/boot-backup.img

fastboot devices
fastboot flash boot Build/boot-agate.img
fastboot reboot
```

Recovery: `fastboot flash boot boot-backup.img` (or the OTA copy).
Do **not** flash preloader/lk/dtbo/vbmeta unless intentionally reworking
the chain. If the device rejects the unsigned boot image, try:

```sh
fastboot --disable-verity --disable-verification flash vbmeta vbmeta.img
```

(uses the stock vbmeta from the fastboot tgz). **[UNVERIFIED]** whether
agate's unlocked BL requires this.

## 8. On-device verification checklist

1. **UART0** (`0x11002000`, 921600 8N1 — confirm baud from LK logs):
   expect `EDK II For MediaTek Project (AArch64)` banner (RELEASE builds;
   DEBUG builds log to the framebuffer instead).
2. **Screen**: LK logo should remain, then UEFI console/GOP output
   (1080x2400). Blank screen => panel not left on by LK (item 7 above).
3. In UEFI shell: `memmap` — verify regions match section 2 (heap ends
   `0x47C80000`, FD at `0x50000000`, reserved FB at `0x7E020000`).
4. `dh -p` / `drivers` — confirm `MT6359PmicDxe`, `MtkGpioDxe`,
   `SimpleFbDxe`, `KeypadDxe`, `GenericKeypadDeviceDxe`,
   `RealTimeClockRuntimeDxe` are loaded (no depex failures).
5. `date` / `time` — RTC via MT6359 (set once, reboot, check it kept).
6. Volume keys in the shell/boot-manager UI (KP matrix), power key
   long-press behavior (combo logic: vol-up+power = 'e', etc.).
7. From Android (before/after, rooted): `cat /proc/iomem`,
   `ls -l /sys/firmware/fdt`, and the mblock dump — fill in the
   [UNVERIFIED] rows of section 3, then extend the memory map.

## 9. Known gaps (do not expect storage/USB yet)

- **UFS host controller**: the driver stack is implemented for
  bring-up under a strict read-only policy (section 11). Clock gate
  (IFRAO3 `0x100010A4`), reset assert/deassert (order matches kernel),
  and refclk HW handshake (HC `0x144`) are all implemented in
  `MtkUfsDxe` with **verified register offsets** from the stock kernel
  (`clk-mt6885.c`, `ufs-mediatek.c`, DT `ti,syscon-reset`). It has
  never run on hardware. No filesystem boot / `fs0:` until verified
  on-device. Remaining UFS gaps: no SMC calls to SCP/ATF (device
  reset, crypto enable, VA09) — these may be needed if the basic
  register-level init doesn't bring the link up.
- **No USB xHCI host driver** for MT6893: USB protocol drivers
  (UsbBusDxe/MassStorage) are present but have no host controller to
  bind to.
- **No embedded DTB**: `DtPlatformDxe` falls back to ACPI; generic
  ACPI tables only. Embedding the stock base DT (+overlays) as
  `gDtPlatformDefaultDtbFileGuid` RAW is a possible next step.
- **Variables are RAM-only** (`PcdEmuVariableNvModeEnable=TRUE`).
- Regulators/fuel gauge/charging: stubbed, never touch hardware.
- No AVB/verified boot, no capsule updates.

## 10. Repo state

Branch `next`. The initial port commits (`6af14f3`, `a312892`) are in.
Current uncommitted changes:

- modified: `Silicon/MediaTek/MT6893Pkg/Drivers/MtkUfsDxe/MtkUfsDxe.c`
  (clock enable + reset de-assertion in PreHce callback)
- modified: `Platform/Xiaomi/agatePkg/agate-port-guide.md` (verified
  UFS clock/reset/power values from stock kernel DT)
- new: `Platform/Xiaomi/agatePkg/Blob/.gitignore` (exclude vendor blobs)
- present (not tracked): `Blob/agate-boot-stock.img` (128 MiB, extracted
  from `agate_global_images_OS1.0.17.0.UKWMIXM` fastboot tgz),
  `Blob/agate-dtbo-stock.img` (86 KiB)
- submodules initialized: `Common/edk2`, `Common/edk2-platforms`

## 11. UFS bring-up (read-only policy)

Agate is UFS (`ro.vendor.mtk_ufs_support=1`). The stock DT confirms the
controller: `ufshci@11270000`, `reg = 0x11270000 + 0x2300`, compatible
`mediatek,mt8183-ufshci`. The MMIO window is already inside the memory
map's `Periphs` device region — no separate map entry.

### Driver chain

```
MtkUfsDxe (registers non-discoverable Ufs device, installs platform protocol)
  -> NonDiscoverablePciDeviceDxe (fabricates PciIo, class 01/09/00)
    -> UfsPciHcDxe (binds on PCI class match, produces gEdkiiUfsHostControllerProtocol)
      -> UfsPassThruDxe [write-protected copy] (produces ExtScsi + UfsDeviceConfig)
        -> ScsiBusDxe -> ScsiDiskDxe (BlockIo) -> PartitionDxe -> Fat
```

`EfiBootManagerConnectAll()` runs in `PlatformBootManagerAfterConsole`,
gated by `gMediaTekTokenSpaceGuid.PcdBmConnectAllAfterConsole`
(default FALSE in `MediaTekPkg.dec`; TRUE only in `agate.dsc`).
`UfsPciHcPei`/`UfsBlockIoPei` are deliberately not used: this firmware
has no PEI phase and the edk2 stack polls for completions
(`MicroSecondDelay` loops), so the DT interrupt (GIC SPI 105) is unused.

### Write protection (the copy under `MT6893Pkg/Drivers/UfsPassThruDxe/`)

The pristine `Common/edk2` module is never referenced by this SoC. The
copy adds five gates, each logging and returning `EFI_ACCESS_DENIED`:

1. **SCSI allowlist** in `UfsPassThruPassThru` — only `0x00` TUR,
   `0x03` REQUEST SENSE, `0x12` INQUIRY, `0x1A` MODE SENSE(6),
   `0x25` READ CAPACITY(16), `0x28` READ(10), `0x5A` MODE SENSE(10),
   `0x88` READ(16), `0x9E` SERVICE ACTION IN(16) with service action
   `0x10` only (16-byte CDB), `0xA0` REPORT LUNS. Everything else is
   denied — no WRITE(10/16), FORMAT UNIT, UNMAP, or vendor actions.
2. **Descriptor writes** denied (`UfsRwDeviceDesc`, `Read == FALSE`).
3. **Attribute writes** denied (`UfsRwAttributes`, `Read == FALSE`);
   the bRefClkFreq write path is additionally inert because the
   platform protocol reports `EdkiiUfsCardRefClkFreqObsolete`.
4. **Flag writes** denied except `fDeviceInit` (`UfsFlagDevInit`, 0x01),
   which `UfsFinishDeviceInitialization()` must set.
5. **External UIC commands** denied
   (`UfsHcDriverInterfaceExecUicCommand`); the only UIC command init
   needs (`UfsUicDmeLinkStartup`) is issued internally by
   `UfsDeviceDetection()`.

The `UfsDeviceConfig` protocol rides on the gated `UfsRw*` functions,
so it is covered automatically.

To re-enable writes later, relax the gates in this copy only — never
re-point the FDF at the pristine module until the policy is lifted
deliberately.

### First-boot expectations (`MtkUfsDxe` logging)

The platform-protocol callback logs five HC registers at every phase
(`PreHce`, `PostHce`, `PreLinkStartup`, `PostLinkStartup`):

| Offset | Label (bring-up plan) |
|---|---|
| 0x00 | Capabilities |
| 0x08 | Version |
| 0x30 | Status |
| 0x34 | Host enable |
| 0x38 | PHY adapter errors |

In `PreHce` there is an explicit `BEFORE`/`AFTER` pair around the first
(Capabilities) read: **no clock/reset programming exists yet**, and
nothing before the payload enables the UFS clock tree (LK does not; the
stock kernel does). So expect one of:

- `BEFORE` logged, no `AFTER` → the read hung on a gated clock/bus.
- All zeros → controller unclocked or in reset.
- Real values → clocks happen to be left on by LK/preloader; proceed.

Next iteration (port from U-Boot / kernel into the `PreHce` callback):

- Clocks: **verified from kernel `clk-mt6885.c` (GATE_IFRAO3).**
  All four UFS clocks share gate register `IFRAO3` at infracfg_ao
  offset `0x0A4` (set), `0x0A8` (clear), `0x0AC` (status):
  - `ufs-clk` (CLK_IFRAO_UFS, 57) → bit 28
  - `ufs-unipro-clk` (CLK_IFRAO_UNIPRO_SYSCLK, 45) → bit 11
  - `ufs-mp-clk` (CLK_IFRAO_UFS_MP_SAP_BCLK, 46) → bit 13
  - `ufs-crypto-clk` (CLK_IFRAO_AES, 58) → bit 29
  Source mux `ufs_sel` is in topckgen `CLK_CFG_12` (set `0x100000D4`,
  lsb 16, width 3); default parent set by LK/preloader — not touched.
- Resets: **verified from stock DT** (`ti,syscon-reset` in
  `infracfg_ao_clk` node at `0x10001000`) and kernel
  `ufs_mtk_host_reset` order:
  - `hci_rst`:    assert `0x10001130` bit 15, deassert `0x10001134` bit 15
  - `unipro_rst`: assert `0x10001140` bit 7,  deassert `0x10001144` bit 7
  - `crypto_rst`: assert `0x10001150` bit 21, deassert `0x10001154` bit 21
  - Kernel order: assert hci→crypto→unipro, wait 100 µs, deassert
    unipro→crypto→hci (reverse). Implemented in `MtkUfsPowerOn`.
- Refclk handshake: **verified from `ufs-mediatek.c`**. HW mode
  (`refclk_ctrl=2`): write `REFCLK_REQUEST` (bit 0) to HC register
  `0x144`, poll until `ACK` (bit 1) mirrors request, timeout 3 ms.
  Implemented in `MtkUfsRefclkRequest`.
- Power: **corrected** — stock DT says `vcc-supply = <&mt_pmic_vemc_ldo_reg>`
  with `vcc-fixed-regulator`. The UFS VCC is the VEMC (external memory
  controller) LDO from the PMIC, marked fixed/always-on. The separate
  `ext_buck_vufs12` buck exists in the DT but is NOT what ufshci
  references. No dynamic regulator enable needed; LK/preloader likely
  already has VEMC on (it initializes DRAM). Do NOT attempt to toggle
  a VUFS regulator.
- Refclk: `mediatek,refclk_ctrl = <2>` (HW mode). The hardware
  controls the reference clock frequency; do not force `bRefClkFreq`.
- Interrupts: GIC SPI 105, level-high — not needed while the stack
  polls.