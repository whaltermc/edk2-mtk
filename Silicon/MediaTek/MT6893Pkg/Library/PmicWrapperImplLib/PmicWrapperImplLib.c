//
// MT6893 PWRAP Configuration
//
// Verified against the Xiaomi agate kernel (agate-u-oss):
//   drivers/misc/mediatek/pmic_wrap/mt6885/pwrap_hal.h
//   drivers/misc/mediatek/pmic_wrap/mt6885/pwrap_hal.c
// The MT6893 PWRAP is non-arbitrated (ArbCap = FALSE); no SWINF registers
// exist. The command format is:
//   bit 31    : write
//   bits 16-30: register address >> 1
//   bits 0-15 : write data
// RDATA bits 0-15 contain read data, bits 16-18 contain the FSM state.
//

#include <Protocol/MtkPmicWrapper.h>

MTK_PWRAP_REG PwrapRegs[] = {
  [PWRAP_INIT_DONE2]         = 0x94,  // INIT_DONE2
  [PWRAP_WACS2_CMD]          = 0xC20, // WACS2_CMD
  [PWRAP_WACS2_VLDCLR]       = 0xC28, // WACS2_VLDCLR
  [PWRAP_WACS2_RDATA]        = 0xC24, // WACS2_RDATA
  [PWRAP_SWINF_2_WDATA_31_0] = 0x0,   // unused (non-arbitrated)
  [PWRAP_SWINF_2_RDATA_31_0] = 0x0,   // unused (non-arbitrated)
};

MTK_PWRAP_PLATFORM_INFO PlatformInfo = {
  0x10026000, // Base (stock base DT: pwrap@10026000)
  PwrapRegs,
  FALSE       // No ARB capability
};
