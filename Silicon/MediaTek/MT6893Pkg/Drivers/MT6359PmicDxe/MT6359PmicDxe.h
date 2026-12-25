#ifndef __MT6359_PMIC_DXE_H__
#define __MT6359_PMIC_DXE_H__

/*
 * MT6359 PMIC constants verified from agate-u-oss:
 *   drivers/misc/mediatek/include/mt-plat/mt6885/include/mach/upmu_hw.h
 *   drivers/misc/mediatek/rtc/mt6358/mtk_rtc_hw.h
 *   drivers/rtc/rtc-mt6358.c
 */
#define MT6359_TOPSTATUS          (0x002A)
#define MT6359_PWRKEY_DEB         (1U << 1)
#define MT6359_HOMEKEY_DEB        (1U << 3)

#define MT6359_RTC_TC_SEC         (0x0592)
#define MT6359_RTC_TC_MIN         (0x0594)
#define MT6359_RTC_TC_HOU         (0x0596)
#define MT6359_RTC_TC_DOM         (0x0598)
#define MT6359_RTC_TC_DOW         (0x059A)
#define MT6359_RTC_TC_MTH         (0x059C)
#define MT6359_RTC_TC_YEA         (0x059E)

#define MT6359_RTC_TC_SEC_MASK    (0x3F)
#define MT6359_RTC_TC_MIN_MASK    (0x3F)
#define MT6359_RTC_TC_HOU_MASK    (0x1F)
#define MT6359_RTC_TC_DOM_MASK    (0x1F)
#define MT6359_RTC_TC_MTH_MASK    (0x0F)
#define MT6359_RTC_TC_YEA_MASK    (0x7F)

#endif // __MT6359_PMIC_DXE_H__
