#include <Uefi.h>

#include <Library/IoLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/DebugLib.h>
#include <Library/TimerLib.h>

#include <Protocol/MT6358Pmic.h>
#include <Protocol/MtkPmicWrapper.h>

#include "MT6359PmicDxe.h"

MTK_PWRAP *PmicWrapper = NULL;

/*
 * PMIC key inputs. The protocol is shared with MT6358 boards so existing
 * keypad and RTC consumers can be reused without changing their GUIDs.
 */

VOID
EFIAPI
PowerButtonDebounce (
  OUT BOOLEAN *isPressed
  )
{
  UINT16 DebReg;

  if (isPressed == NULL) {
    return;
  }
  *isPressed = FALSE;

  if (PmicWrapper == NULL || PmicWrapper->Read16 == NULL) {
    return;
  }

  PmicWrapper->Read16 (MT6359_TOPSTATUS, &DebReg);
  // TOPSTATUS.PWRKEY_DEB is 1 when released and 0 when pressed.
  *isPressed = ((DebReg & MT6359_PWRKEY_DEB) == 0) ? TRUE : FALSE;
}

VOID
EFIAPI
HomeButtonDebounce (
  OUT BOOLEAN *isPressed
  )
{
  if (isPressed == NULL) {
    return;
  }

  // Agate has no PMIC home key; do not report a phantom key press.
  *isPressed = FALSE;
}

/*
 * Regulator interfaces are kept for protocol compatibility only. MT6359P
 * regulator register maps and voltage tables have not been verified for
 * agate, so these functions never write hardware and report failure via
 * debug output/zeroed outputs instead of copying MT6358 values.
 */

VOID
EFIAPI
LdoStatus (
  IN  UINT32   LdoId,
  OUT BOOLEAN *Status
  )
{
  if (Status != NULL) {
    *Status = FALSE;
  }
  DEBUG ((DEBUG_WARN,
          "MT6359PmicDxe: LdoStatus(%u) is unsupported/unverified\n", LdoId));
}

VOID
EFIAPI
LdoControl (
  IN UINT32  LdoId,
  IN BOOLEAN Ctrl
  )
{
  DEBUG ((DEBUG_WARN,
          "MT6359PmicDxe: LdoControl(%u, %u) is unsupported/unverified\n",
          LdoId, Ctrl));
}

VOID
EFIAPI
LdoGetVoltage (
  IN  UINT32  LdoId,
  OUT UINT32 *Voltage
  )
{
  if (Voltage != NULL) {
    *Voltage = 0;
  }
  DEBUG ((DEBUG_WARN,
          "MT6359PmicDxe: LdoGetVoltage(%u) is unsupported/unverified\n",
          LdoId));
}

VOID
EFIAPI
LdoSetVoltage (
  IN UINT32 LdoId,
  IN UINT32 Voltage
  )
{
  DEBUG ((DEBUG_WARN,
          "MT6359PmicDxe: LdoSetVoltage(%u, %u) is unsupported/unverified\n",
          LdoId, Voltage));
}

VOID
EFIAPI
BuckGetMicroVoltage (
  IN  UINT32  BuckId,
  OUT UINT32 *MicroVoltage
  )
{
  if (MicroVoltage != NULL) {
    *MicroVoltage = 0;
  }
  DEBUG ((DEBUG_WARN,
          "MT6359PmicDxe: BuckGetMicroVoltage(%u) is unsupported/unverified\n",
          BuckId));
}

VOID
EFIAPI
BuckSetMicroVoltage (
  IN UINT32 BuckId,
  IN UINT32 MicroVoltage
  )
{
  DEBUG ((DEBUG_WARN,
          "MT6359PmicDxe: BuckSetMicroVoltage(%u, %u) is unsupported/unverified\n",
          BuckId, MicroVoltage));
}

VOID
EFIAPI
RtcGetTime (
  OUT EFI_TIME *Time
  )
{
  UINT16 Second, Minute, Hour, Day, Month, Year, SecondCheck;
  UINT32 Attempt;

  if (Time == NULL) {
    return;
  }

  ZeroMem (Time, sizeof (*Time));
  Time->TimeZone = EFI_UNSPECIFIED_TIMEZONE;

  if (PmicWrapper == NULL || PmicWrapper->Read16 == NULL) {
    return;
  }

  /*
   * Mirror the kernel's RTC read sequence:
   *   drivers/rtc/rtc-mt6358.c: mtk_rtc_read_time()
   * Read a snapshot, then re-read seconds; if the second counter carried
   * during the snapshot, discard it and retry.
   */
  for (Attempt = 0; Attempt < 4; Attempt++) {
    PmicWrapper->Read16 (MT6359_RTC_TC_SEC, &Second);
    PmicWrapper->Read16 (MT6359_RTC_TC_MIN, &Minute);
    PmicWrapper->Read16 (MT6359_RTC_TC_HOU, &Hour);
    PmicWrapper->Read16 (MT6359_RTC_TC_DOM, &Day);
    PmicWrapper->Read16 (MT6359_RTC_TC_MTH, &Month);
    PmicWrapper->Read16 (MT6359_RTC_TC_YEA, &Year);

    Second &= MT6359_RTC_TC_SEC_MASK;
    Minute &= MT6359_RTC_TC_MIN_MASK;
    Hour   &= MT6359_RTC_TC_HOU_MASK;
    Day    &= MT6359_RTC_TC_DOM_MASK;
    Month  &= MT6359_RTC_TC_MTH_MASK;
    Year   &= MT6359_RTC_TC_YEA_MASK;

    PmicWrapper->Read16 (MT6359_RTC_TC_SEC, &SecondCheck);
    SecondCheck &= MT6359_RTC_TC_SEC_MASK;
    if (SecondCheck >= Second) {
      break;
    }
  }

  Time->Second     = (UINT8)Second;
  Time->Minute     = (UINT8)Minute;
  Time->Hour       = (UINT8)Hour;
  Time->Day        = (UINT8)Day;
  Time->Month      = (UINT8)Month;
  Time->Year       = (UINT16)(2000 + Year);
  Time->Nanosecond = 0;
  Time->Daylight   = 0;
  Time->Pad1       = 0;
  Time->Pad2       = 0;
}

MT6358_PMIC MtkPmic = {
  PowerButtonDebounce,
  HomeButtonDebounce,
  LdoStatus,
  LdoControl,
  LdoGetVoltage,
  LdoSetVoltage,
  BuckGetMicroVoltage,
  BuckSetMicroVoltage,
  RtcGetTime,
};

EFI_STATUS
EFIAPI
MT6359PmicInitialize (
  IN EFI_HANDLE ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  EFI_STATUS Status;

  Status = gBS->LocateProtocol (
      &gMediaTekPmicWrapperProtocolGuid, NULL, (VOID **)&PmicWrapper);
  if (EFI_ERROR (Status)) {
    PmicWrapper = NULL;
    DEBUG ((DEBUG_ERROR,
            "MT6359PmicDxe: failed to get pmic wrapper protocol, Status = %r!\n",
            Status));
    return Status;
  }

  Status = gBS->InstallMultipleProtocolInterfaces (
      &ImageHandle,
      &gMediaTekMT6358PmicProtocolGuid,
      &MtkPmic,
      NULL);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR,
            "MT6359PmicDxe: Failed to install protocol, Status = %r\n", Status));
    return Status;
  }

  return EFI_SUCCESS;
}
