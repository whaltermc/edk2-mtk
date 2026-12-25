#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BitmapLib.h>
#include <Library/KeypadDeviceImplLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/IoLib.h>
#include <Library/DebugLib.h>
#include <Protocol/MT6358Pmic.h>
#include <Protocol/KeypadDevice.h>

/*
 * Agate (MT6893) keypad wiring, verified from the stock DTBO keypad
 * fragment and the agate-u-oss keypad driver:
 *   keypad base            : 0x10010000
 *   KP_MEM1                : base + 0x04
 *   KP_EN                  : base + 0x24
 *   bit 0 of KP_MEM1       : volume up   (active low)
 *   bit 1 of KP_MEM1       : volume down (active low)
 *   power key              : MT6359 PMIC TOPSTATUS.PWRKEY_DEB bit 1
 * No PMIC home key and no GPIO volume keys are present on this board.
 */
#define MT6893_KP_BASE          0x10010000
#define MT6893_KP_MEM1          (MT6893_KP_BASE + 0x04)
#define MT6893_KP_EN            (MT6893_KP_BASE + 0x24)
#define MT6893_KP_ENABLE        0x0001

#define MT6893_KP_MEM1_VOLUP    (1U << 0)
#define MT6893_KP_MEM1_VOLDOWN  (1U << 1)

typedef enum {
  KEY_DEVICE_TYPE_UNKNOWN,
  KEY_DEVICE_TYPE_KP_MEM1,
  KEY_DEVICE_TYPE_PMIC
} KEY_DEVICE_TYPE;

typedef struct {
  KEY_CONTEXT     EfiKeyContext;
  BOOLEAN         IsValid;
  KEY_DEVICE_TYPE DeviceType;
  UINT32          BitMask;
  UINT32          Button;
} KEY_CONTEXT_PRIVATE;

MT6358_PMIC *MtkPmic = NULL;

UINTN gBitmapScanCodes[BITMAP_NUM_WORDS(0x18)]    = {0};
UINTN gBitmapUnicodeChars[BITMAP_NUM_WORDS(0x7f)] = {0};

EFI_KEY_DATA gKeyDataPowerDown = {.Key = {
                                      .UnicodeChar = (CHAR16)'s',
                                  }};

EFI_KEY_DATA gKeyDataPowerUp = {.Key = {
                                    .UnicodeChar = (CHAR16)'e',
                                }};

EFI_KEY_DATA gKeyDataPowerLongpress = {.Key = {
                                           .UnicodeChar = (CHAR16)' ',
                                       }};

#define MS2NS(ms) (((UINT64)(ms)) * 1000000ULL)

STATIC inline VOID
KeySetState(UINT16 ScanCode, CHAR16 UnicodeChar, BOOLEAN Value)
{
  if (ScanCode && ScanCode < 0x18) {
    if (Value)
      BitmapSet(gBitmapScanCodes, ScanCode);
    else
      BitmapClear(gBitmapScanCodes, ScanCode);
  }

  if (UnicodeChar && UnicodeChar < 0x7f) {
    if (Value)
      BitmapSet(gBitmapUnicodeChars, UnicodeChar);
    else
      BitmapClear(gBitmapUnicodeChars, UnicodeChar);
  }
}

STATIC inline BOOLEAN KeyGetState(UINT16 ScanCode, CHAR16 UnicodeChar)
{
  if (ScanCode && ScanCode < 0x18) {
    if (!BitmapTest(gBitmapScanCodes, ScanCode))
      return FALSE;
  }

  if (UnicodeChar && UnicodeChar < 0x7f) {
    if (!BitmapTest(gBitmapUnicodeChars, UnicodeChar))
      return FALSE;
  }

  return TRUE;
}

STATIC inline VOID LibKeyInitializeKeyContext(KEY_CONTEXT *Context)
{
  SetMem(&Context->KeyData, sizeof(Context->KeyData), 0);
  Context->Time      = 0;
  Context->State     = KEYSTATE_RELEASED;
  Context->Repeat    = FALSE;
  Context->Longpress = FALSE;
}

STATIC inline VOID LibKeyUpdateKeyStatus(
    KEY_CONTEXT *Context, KEYPAD_RETURN_API *KeypadReturnApi, BOOLEAN IsPressed,
    UINT64 Delta)
{
  // keep track of the actual state
  KeySetState(
      Context->KeyData.Key.ScanCode, Context->KeyData.Key.UnicodeChar,
      IsPressed);

  // update key time
  Context->Time += Delta;

  switch (Context->State) {
  case KEYSTATE_RELEASED:
    if (IsPressed) {
      // change to pressed
      Context->Time  = 0;
      Context->State = KEYSTATE_PRESSED;
    }
    break;

  case KEYSTATE_PRESSED:
    if (IsPressed) {
      // keyrepeat
      if (Context->Repeat && Context->Time >= MS2NS(200)) {
        KeypadReturnApi->PushEfikeyBufTail(KeypadReturnApi, &Context->KeyData);
        Context->Time   = 0;
        Context->Repeat = TRUE;
      }

      else if (!Context->Longpress && Context->Time >= MS2NS(500)) {
        // POWER, handle key combos
        if (Context->KeyData.Key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
          if (KeyGetState(SCAN_DOWN, 0)) {
            // report 's'
            KeypadReturnApi->PushEfikeyBufTail(
                KeypadReturnApi, &gKeyDataPowerDown);
          }
          else if (KeyGetState(SCAN_UP, 0)) {
            // report 'e'
            KeypadReturnApi->PushEfikeyBufTail(
                KeypadReturnApi, &gKeyDataPowerUp);
          }
          else {
            // report spacebar
            KeypadReturnApi->PushEfikeyBufTail(
                KeypadReturnApi, &gKeyDataPowerLongpress);
          }
        }

        // post first keyrepeat event
        else {
          // only start keyrepeat if we're not doing a combo
          if (!KeyGetState(0, CHAR_CARRIAGE_RETURN)) {
            KeypadReturnApi->PushEfikeyBufTail(
                KeypadReturnApi, &Context->KeyData);
            Context->Time   = 0;
            Context->Repeat = TRUE;
          }
        }

        Context->Longpress = TRUE;
      }
    }

    else {
      if (!Context->Longpress) {
        // we supressed down, so report it now
        KeypadReturnApi->PushEfikeyBufTail(KeypadReturnApi, &Context->KeyData);
        Context->State = KEYSTATE_LONGPRESS_RELEASE;
      }

      else if (Context->Time >= MS2NS(10)) {
        // we reported another key already
        Context->Time      = 0;
        Context->Repeat    = FALSE;
        Context->Longpress = FALSE;
        Context->State     = KEYSTATE_RELEASED;
      }
    }
    break;

  case KEYSTATE_LONGPRESS_RELEASE:
    // change to released
    Context->Time      = 0;
    Context->Repeat    = FALSE;
    Context->Longpress = FALSE;
    Context->State     = KEYSTATE_RELEASED;
    break;

  default:
    ASSERT(FALSE);
    break;
  }
}

STATIC KEY_CONTEXT_PRIVATE KeyContextVolumeDown;
STATIC KEY_CONTEXT_PRIVATE KeyContextVolumeUp;
STATIC KEY_CONTEXT_PRIVATE KeyContextPower;

STATIC KEY_CONTEXT_PRIVATE *KeyList[] = { &KeyContextVolumeDown, &KeyContextVolumeUp, &KeyContextPower };

STATIC
VOID KeypadInitializeKeyContextPrivate(KEY_CONTEXT_PRIVATE *Context)
{
  Context->IsValid     = FALSE;
  Context->DeviceType  = KEY_DEVICE_TYPE_UNKNOWN;
  Context->BitMask     = 0;
  Context->Button      = 0;
}

/*
 * Lazily locate the PMIC protocol. Must not run from the library
 * constructor: gBS may not be usable yet at that point. Retrying on
 * every scan is cheap and tolerates MT6359PmicDxe loading late.
 */
STATIC
EFI_STATUS
KeypadEnsurePmic(VOID)
{
  EFI_STATUS Status;

  if (MtkPmic != NULL) {
    return EFI_SUCCESS;
  }

  Status = gBS->LocateProtocol (
      &gMediaTekMT6358PmicProtocolGuid, NULL, (VOID **)&MtkPmic);
  if (EFI_ERROR (Status)) {
    MtkPmic = NULL;
  }
  return Status;
}

RETURN_STATUS
EFIAPI
KeypadDeviceImplConstructor(VOID)
{
  UINTN                Index;
  KEY_CONTEXT_PRIVATE *StaticContext;

  // Reset all keys
  for (Index = 0; Index < (sizeof(KeyList) / sizeof(KeyList[0])); Index++) {
    KeypadInitializeKeyContextPrivate(KeyList[Index]);
  }

  // Volume keys are wired to the hardware keypad matrix, not GPIOs.
  StaticContext             = &KeyContextVolumeUp;
  StaticContext->DeviceType = KEY_DEVICE_TYPE_KP_MEM1;
  StaticContext->BitMask    = MT6893_KP_MEM1_VOLUP;
  StaticContext->IsValid    = TRUE;

  StaticContext             = &KeyContextVolumeDown;
  StaticContext->DeviceType = KEY_DEVICE_TYPE_KP_MEM1;
  StaticContext->BitMask    = MT6893_KP_MEM1_VOLDOWN;
  StaticContext->IsValid    = TRUE;

  // Power key is exposed by the MT6359 PMIC. Mark it valid
  // unconditionally; the protocol is located lazily in GetKeys.
  StaticContext             = &KeyContextPower;
  StaticContext->DeviceType = KEY_DEVICE_TYPE_PMIC;
  StaticContext->Button     = 1;
  StaticContext->IsValid    = TRUE;

  // Make sure the hardware keypad block is enabled.
  MmioWrite16 (MT6893_KP_EN, MT6893_KP_ENABLE);

  return RETURN_SUCCESS;
}

EFI_STATUS EFIAPI KeypadDeviceImplReset(KEYPAD_DEVICE_PROTOCOL *This)
{
  ZeroMem (gBitmapScanCodes, sizeof (gBitmapScanCodes));
  ZeroMem (gBitmapUnicodeChars, sizeof (gBitmapUnicodeChars));

  LibKeyInitializeKeyContext(&KeyContextVolumeDown.EfiKeyContext);
  KeyContextVolumeDown.EfiKeyContext.KeyData.Key.ScanCode = SCAN_DOWN;

  LibKeyInitializeKeyContext(&KeyContextVolumeUp.EfiKeyContext);
  KeyContextVolumeUp.EfiKeyContext.KeyData.Key.ScanCode = SCAN_UP;

  LibKeyInitializeKeyContext(&KeyContextPower.EfiKeyContext);
  KeyContextPower.EfiKeyContext.KeyData.Key.UnicodeChar = CHAR_CARRIAGE_RETURN;

  return EFI_SUCCESS;
}

EFI_STATUS KeypadDeviceImplGetKeys(
    KEYPAD_DEVICE_PROTOCOL *This, KEYPAD_RETURN_API *KeypadReturnApi,
    UINT64 Delta)
{
    BOOLEAN IsPressed;
    UINTN Index;
    UINT16 KeypadMem1 = 0;
    BOOLEAN HaveKeypadState = FALSE;

    if (KeypadReturnApi == NULL) {
      return EFI_INVALID_PARAMETER;
    }

    for (Index = 0; Index < (sizeof(KeyList) / sizeof(KeyList[0])); Index++) {
        KEY_CONTEXT_PRIVATE *Context = KeyList[Index];

        // check if this is a valid key
        if (Context->IsValid == FALSE)
            continue;

        IsPressed = FALSE;

        // get status
        if (Context->DeviceType == KEY_DEVICE_TYPE_KP_MEM1) {
            if (!HaveKeypadState) {
              KeypadMem1 = MmioRead16 (MT6893_KP_MEM1);
              HaveKeypadState = TRUE;
            }
            // Matrix bits are active low: 0 means pressed.
            IsPressed = ((KeypadMem1 & Context->BitMask) == 0) ? TRUE : FALSE;
        } else if (Context->DeviceType == KEY_DEVICE_TYPE_PMIC) {
          if (KeypadEnsurePmic () == EFI_SUCCESS && MtkPmic != NULL &&
              MtkPmic->PowerButtonDebounce != NULL) {
            MtkPmic->PowerButtonDebounce (&IsPressed);
          } else {
            IsPressed = FALSE;
          }
        } else {
          continue;
        }

        LibKeyUpdateKeyStatus(
            &Context->EfiKeyContext, KeypadReturnApi, IsPressed, Delta);
    }

    return EFI_SUCCESS;
}
