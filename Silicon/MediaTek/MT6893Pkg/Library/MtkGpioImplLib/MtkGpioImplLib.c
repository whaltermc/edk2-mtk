/*
 * MT6893 GPIO Configuration
 *
 * Base address and register offsets come from the stock MT6893 DT
 * (mediatek,mt6885-pinctrl at 0x10005000). The DT gpio-ranges cell ends at
 * 0xdc (220 pins, valid indices 0..219).
 *
 * The stock base DT does not contain the per-pin drive/R0/R1/pull tables
 * needed by GpioSetDrv/GpioSetR0/GpioSetR1/GpioSetPupd. They are left empty
 * (table counts are zero) so those operations fail safely instead of using
 * guessed MediaTek IOCFG addresses. Populate them only from a verified
 * pinctrl-mt6885 / board DTBO dump.
 */

#include <Protocol/MtkGpio.h>

MTK_GPIO_PLATFORM_INFO PlatformInfo = {
  .BaseAddr       = 0x10005000,
  .SetOffset      = 0x4,
  .ResetOffset    = 0x8,
  .DirOffset      = 0x0,
  .DataOutOffset  = 0x100,
  .DataInOffset   = 0x200,
  .ModeOffset     = 0x300,
  .MaxPin         = 219,
  .DrvTableCount  = 0,
  .RTableCount    = 0,
  .PupdTableCount = 0
};

struct MTK_GPIO_DRV_TABLE DrvTable[1] = {{0}};
struct MTK_GPIO_R_TABLE RTable[1] = {{0}};
struct MTK_GPIO_PUPD_TABLE PupdTable[1] = {{0}};
