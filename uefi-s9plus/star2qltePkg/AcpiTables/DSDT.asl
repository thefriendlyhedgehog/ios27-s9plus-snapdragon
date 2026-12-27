/** @file
  The S9+'s DSDT: the eight CPUs (Napali's DSDT_Minimal) and the devices
  WinPE has drivers for in the box, taken from Mu-Silicium's LG V35
  (caymanslm) Snapdragon 845 DSDT and checked against Lineage's DT
  (hwinfo/running.dts).

  None of them depends on the PEP (\_SB.PEP0, Qualcomm's power driver,
  which WinPE doesn't have): Windows would hold them back until it started.
  They run on what UEFI left powered and clocked.

  build.sh compiles it to DSDT.aml with iasl.
**/

DefinitionBlock ("DSDT.aml", "DSDT", 2, "QCOMM ", "SDM845 ", 3)
{
    Scope (\_SB)
    {
        Device (CPU0)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 0)

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU1)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 1)

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU2)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 2)

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU3)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 3)

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU4)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 4)

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU5)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 5)

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU6)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 6)

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU7)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 7)

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        // The TLMM (pinctrl@3400000), Qualcomm's GPIO controller: qcgpio
        // (QCOM0217, from the Snapdragon 850 driver set) drives it. Its
        // summary interrupt is SPI 208 (GIC 240), listed three times as on
        // the V35; the edge ones are PDC interrupts for the wake-capable
        // pins qcgpio's INF maps (GPIO 126 to virtual pin 192, PDC 101).
        // OFNI is the pin count, 150
        Device (GIO0)
        {
            Name (_HID, "QCOM0217")
            Name (_UID, 0)

            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x03400000, 0x00C00000)
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 240 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 240 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 240 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Shared) { 648 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Shared) { 568 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Shared) { 646 }
                })
                Return (RBUF)
            }

            Method (OFNI, 0, NotSerialized)
            {
                Return (Buffer (2) { 0x96, 0x00 })
            }
        }

        Include ("Touch.asl")

        // The microSD slot's controller (sdhci@8804000, SDCC2): sdbus.inf
        // drives QCOM2466 as a standard SDHCI. hc_irq is SPI 204 (GIC 236).
        // The controller never sees the card (Present State says no card):
        // card detect is TLMM GPIO 126 (cd-gpios, active low), as on the
        // V35, which qcgpio reports as virtual pin 192. sdbus doesn't read
        // that GPIO at all, though: WinPE's startnet.cmd marks the slot
        // non-removable (NonremovableDevice), which sdbus takes to hold a
        // card. (A child with _RMV 0, which sdbus reads for some hosts,
        // doesn't do it for this one). So SDC2 has no GPIO resources and no
        // dependency on GIO0: an installed Windows boots from the card, and
        // with them sdbus would wait for the GPIO driver for nothing
        Device (SDC2)
        {
            Name (_HID, "QCOM2466")
            Name (_CID, "ACPIQCOM2466")
            Name (_UID, 1)
            Name (_CCA, 0)

            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x08804000, 0x00001000)
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 236 }
                })
                Return (RBUF)
            }

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        // The USB port's DWC3 (dwc3@a600000) as a device only, for USB
        // debugging from WinPE. The V35 has it under a role switch (URS0,
        // urssynopsys) with ufxsynopsys on the function side, but its
        // Qualcomm IDs install Qualcomm's filter driver, which WinPE doesn't
        // have; INT3445 takes ufxsynopsys's generic section instead.
        // UsbStartDxe leaves the port ready: switch, SMMU stream (USB
        // shares SDC2's context bank, so _CCA 0 as there), clocks, PHYs and
        // VBUS override. The core interrupt is SPI 133 (GIC 165), the power
        // event one SPI 130 (GIC 162). The _DSMs are the V35's UFN0's
        Device (UFN0)
        {
            Name (_HID, "INT3445")
            Name (_UID, 0)
            Name (_CCA, 0)
            Name (_S0W, 3)

            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x0A600000, 0x00100000)
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 165 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, SharedAndWake) { 162 }
                })
                Return (RBUF)
            }

            Method (_DSM, 4, NotSerialized)
            {
                If (Arg0 == ToUUID ("fe56cfeb-49d5-4378-a8a2-2978dbe54ad2"))
                {
                    If (Arg2 == 0)
                    {
                        If (Arg1 == 0) { Return (Buffer (1) { 0x03 }) }
                        Return (Buffer (1) { 0x01 })
                    }
                    If (Arg2 == 1) { Return (0x20) }
                }
                ElseIf (Arg0 == ToUUID ("18de299f-9476-4fc9-b43b-8aeb713ed751"))
                {
                    If (Arg2 == 0)
                    {
                        If (Arg1 == 0) { Return (Buffer (1) { 0x03 }) }
                        Return (Buffer (1) { 0x01 })
                    }
                    If (Arg2 == 1) { Return (0x39) }
                }
                Return (Buffer (1) { 0x00 })
            }

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Include ("Smmu.asl")
        Include ("Pmic.asl")
        Include ("Pep.asl")
        Include ("Subsys.asl")
    }
}
