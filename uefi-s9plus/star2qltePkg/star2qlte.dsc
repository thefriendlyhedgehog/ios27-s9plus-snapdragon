##
#
#  Copyright (c) 2011 - 2022, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2020, Intel Corporation. All rights reserved.
#  Copyright (c) 2018, Bingxing Wang. All rights reserved.
#  Copyright (c) Microsoft Corporation.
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
  PLATFORM_NAME                  = star2qlte
  PLATFORM_GUID                  = A74B04CE-9A00-48D6-B8F6-36ADA0B9A854
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/star2qltePkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE|DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = star2qltePkg/star2qlte.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 0

!include NapaliPkg/NapaliPkg.dsc.inc

[PcdsFixedAtBuild]
  #
  # DDR Memory
  #
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x80000000

  #
  # UEFI Stack
  #
  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0x9FF90000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000

  #
  # SMBIOS
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Samsung"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Galaxy S9+"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"SM-G965U1"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"Galaxy S9+_SM-G965U1"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"Galaxy S9+"

  #
  # Simple Frame Buffer
  #
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1440
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|2960
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32

  #
  # No pause after each line of the on-screen DEBUG log (Silicium's default is
  # 10 ms a line, several seconds a boot)
  #
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferDelay|0

  #
  # Platform PEI
  #
  gQcomPkgTokenSpaceGuid.PcdPlatformType|"LA"

[LibraryClasses]
  #
  # Memory Libraries
  #
  MemoryMapLib|star2qltePkg/Library/MemoryMapLib/MemoryMapLib.inf

  #
  # QCOM Libraries
  #
  ConfigurationMapLib|star2qltePkg/Library/ConfigurationMapLib/ConfigurationMapLib.inf

  #
  # Clock: the build time plus time since power-on, in place of Silicium's
  # RealTimeClockLibNull, whose day 0 makes FAT's SetInfo (and so every UEFI
  # Shell redirect into a new file) fail
  #
  RealTimeClockLib|star2qltePkg/Library/RealTimeClockLib/RealTimeClockLib.inf

  #
  # ext4, read-only (Ext4Pkg)
  #
  BaseUcs2Utf8Lib|RedfishPkg/Library/BaseUcs2Utf8Lib/BaseUcs2Utf8Lib.inf

[Components]
  #
  # ext4, read-only: /cache and the phone's other ext4 partitions
  #
  Ext4Pkg/Ext4Dxe/Ext4Dxe.inf

  #
  # Side keys as menu keys: Power is Enter, Bixby is Escape
  #
  star2qltePkg/Drivers/KeyMapDxe/KeyMapDxe.inf

  #
  # What an OS does with UEFI after ExitBootServices, saved where Lineage
  # reads pmsg (for Windows, which shows nothing until late)
  #
  star2qltePkg/Drivers/RtLogDxe/RtLogDxe.inf

  #
  # The USB port ready for an OS's USB function stack: the MAX77705 switch,
  # an SMMU stream match and the controller started, at ReadyToBoot
  #
  star2qltePkg/Drivers/UsbStartDxe/UsbStartDxe.inf

  #
  # The CPU clusters and the L3 at a working speed (the OSM's perf state)
  # for an OS that leaves them as they are, at ReadyToBoot. Its DEBUG errors
  # go out as status codes, which RtLogDxe logs
  #
  star2qltePkg/Drivers/CpuPerfDxe/CpuPerfDxe.inf {
    <LibraryClasses>
      DebugLib|MdeModulePkg/Library/PeiDxeDebugLibReportStatusCode/PeiDxeDebugLibReportStatusCode.inf
    <PcdsFixedAtBuild>
      gEfiMdePkgTokenSpaceGuid.PcdReportStatusCodePropertyMask|0x04
  }

  #
  # The text console at 2x, through a scaled view of the screen
  #
  star2qltePkg/Drivers/ScaledConsoleDxe/ScaledConsoleDxe.inf

  #
  # ACPI tables, for Windows (Linux keeps using the DT): Silicium-ACPI's
  # minimal Snapdragon 845 set, as on the OnePlus 6
  #
  star2qltePkg/AcpiTables/AcpiTables.inf

  #
  # What UEFI sees, read back from Lineage (card.sh logs)
  #
  star2qltePkg/Application/S9Diag/S9Diag.inf

  #
  # ExitBootServices and SetVirtualAddressMap the way Windows calls them,
  # logged by RtLogDxe (Linux never calls SetVirtualAddressMap here)
  #
  star2qltePkg/Application/SvamTest/SvamTest.inf

  #
  # After ExitBootServices, what an OS kernel does with EL1's registers, one
  # step at a time, logged by RtLogDxe (what Samsung's hypervisor allows)
  #
  star2qltePkg/Application/HypProbe/HypProbe.inf
  star2qltePkg/Application/UsbLink/UsbLink.inf

  #
  # UEFI Shell, built as a separate app (Build/.../AARCH64/Shell.efi) to boot
  # from a card; it isn't in the FD
  #
  ShellPkg/Application/Shell/Shell.inf {
    <PcdsFixedAtBuild>
      gEfiShellPkgTokenSpaceGuid.PcdShellLibAutoInitialize|FALSE
      # Run startup.nsh straight away, no 5 s countdown
      gEfiShellPkgTokenSpaceGuid.PcdShellDefaultDelay|0
    <LibraryClasses>
      ShellLib|ShellPkg/Library/UefiShellLib/UefiShellLib.inf
      ShellCommandLib|ShellPkg/Library/UefiShellCommandLib/UefiShellCommandLib.inf
      ShellCEntryLib|ShellPkg/Library/UefiShellCEntryLib/UefiShellCEntryLib.inf
      HandleParsingLib|ShellPkg/Library/UefiHandleParsingLib/UefiHandleParsingLib.inf
      BcfgCommandLib|ShellPkg/Library/UefiShellBcfgCommandLib/UefiShellBcfgCommandLib.inf
      OrderedCollectionLib|MdePkg/Library/BaseOrderedCollectionRedBlackTreeLib/BaseOrderedCollectionRedBlackTreeLib.inf
      FileHandleLib|MdePkg/Library/UefiFileHandleLib/UefiFileHandleLib.inf
      SortLib|MdeModulePkg/Library/UefiSortLib/UefiSortLib.inf
      NULL|ShellPkg/Library/UefiShellLevel2CommandsLib/UefiShellLevel2CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellLevel1CommandsLib/UefiShellLevel1CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellLevel3CommandsLib/UefiShellLevel3CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellDriver1CommandsLib/UefiShellDriver1CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellInstall1CommandsLib/UefiShellInstall1CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellDebug1CommandsLib/UefiShellDebug1CommandsLib.inf
  }
