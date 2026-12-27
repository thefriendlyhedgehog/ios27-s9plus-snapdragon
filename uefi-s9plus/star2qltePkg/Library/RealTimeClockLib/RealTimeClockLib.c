/** @file
  A clock with no RTC behind it: the build's date and time plus the time
  since power-on (the ARM generic timer).

  Replaces Silicium's RealTimeClockLibNull, which returns 2019-01-<days since
  power-on>, so day 0 for the whole first day. FAT accepts that when it stamps
  a new file, but its SetInfo rejects it with EFI_INVALID_PARAMETER, and the
  UEFI Shell does a SetInfo right after creating every file it redirects into.
**/

#include <PiDxe.h>
#include <Library/ArmGenericTimerCounterLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/RealTimeClockLib.h>
#include <Library/TimeBaseLib.h>
#include <Library/TimerLib.h>

// Seconds since 1970 at build time, from __DATE__ ("Mmm dd yyyy") and
// __TIME__ ("hh:mm:ss")
STATIC
UINTN
BuildEpoch (
  VOID
  )
{
  STATIC CONST CHAR8  Months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  CONST CHAR8         *Date    = __DATE__;
  CONST CHAR8         *Clock   = __TIME__;
  EFI_TIME            Time;
  UINTN               Index;

  ZeroMem (&Time, sizeof (Time));
  Time.Month = 1;
  for (Index = 0; Index < 12; Index++) {
    if ((Months[Index * 3] == Date[0]) && (Months[Index * 3 + 1] == Date[1]) && (Months[Index * 3 + 2] == Date[2])) {
      Time.Month = (UINT8)(Index + 1);
    }
  }

  Time.Day    = (UINT8)(((Date[4] == ' ') ? 0 : (Date[4] - '0')) * 10 + (Date[5] - '0'));
  Time.Year   = (UINT16)((Date[7] - '0') * 1000 + (Date[8] - '0') * 100 + (Date[9] - '0') * 10 + (Date[10] - '0'));
  Time.Hour   = (UINT8)((Clock[0] - '0') * 10 + (Clock[1] - '0'));
  Time.Minute = (UINT8)((Clock[3] - '0') * 10 + (Clock[4] - '0'));
  Time.Second = (UINT8)((Clock[6] - '0') * 10 + (Clock[7] - '0'));

  return EfiTimeToEpoch (&Time);
}

EFI_STATUS
EFIAPI
LibGetTime (
  OUT EFI_TIME               *Time,
  OUT EFI_TIME_CAPABILITIES  *Capabilities
  )
{
  UINT32  Freq;

  if (Time == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Freq = ArmGenericTimerGetTimerFreq ();
  ASSERT (Freq != 0);
  if (Freq == 0) {
    return EFI_DEVICE_ERROR;
  }

  if (Capabilities != NULL) {
    Capabilities->Accuracy   = 0;
    Capabilities->Resolution = 1;
    Capabilities->SetsToZero = FALSE;
  }

  EpochToEfiTime (BuildEpoch () + (UINTN)(GetPerformanceCounter () / Freq), Time);
  Time->Nanosecond = 0;
  Time->TimeZone   = EFI_UNSPECIFIED_TIMEZONE;
  Time->Daylight   = 0;
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
LibSetTime (
  IN EFI_TIME  *Time
  )
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
LibGetWakeupTime (
  OUT BOOLEAN   *Enabled,
  OUT BOOLEAN   *Pending,
  OUT EFI_TIME  *Time
  )
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
LibSetWakeupTime (
  IN BOOLEAN    Enabled,
  OUT EFI_TIME  *Time
  )
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
LibRtcInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  return EFI_SUCCESS;
}
