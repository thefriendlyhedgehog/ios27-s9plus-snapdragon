/** @file
  The S9+'s touchscreen for Windows: an include for DSDT.asl's Scope
  (\_SB), after GIO0 (Include ("Touch.asl")). s9touch 1.0.0.3 drives it
  (windows-s9plus/README.md, "Results", 2026-10-30).

  Samsung S6SY761 (sec_ts, firmware y761_star2 in its own flash; device
  ID AC 37 61, panel 4096 x 4096) at I2C address 0x48 on Linux's i2c11.
  That bus's serial engine (QUPv3 wrapper 1 SE3, 0x00A8C000) moves data
  only through GPI DMA (its FIFO is disabled), so our driver,
  windows-s9plus/s9touch, bit-bangs the bus on the engine's pins instead,
  TLMM 31 (SDA) and 32 (SCL), which UEFI leaves as plain GPIOs. Its
  interrupt is TLMM 120, level low.

  Power: the S2DOS05's LDO2 (1.8 V) and LDO3 (3.0 V), off when UEFI
  hands off (EN reads 0x19: only the panel's LDO1, LDO4 and buck). The
  driver turns them on itself, as Linux's s6sy761 driver does: the
  S2DOS05 is at 0x60 on TLMM 127/128 (bit-banged in Linux too), EN is
  register 0x03, bits 1 and 2. TouchProbe 3 (batch 3) did that and the
  chip came up: BOOT_STATUS 0x20, a BOOT_COMPLETE event, its interrupt
  released once read.

  All of it is the TLMM's registers (0x03400000), which GIO0 claims for
  qcgpio, so TSC1 claims none of them: the driver maps the five pins'
  registers itself and finds them in _DSD. It polls pin 120 at first;
  with qcgpio installed, a GpioInt on GIO0 pin 120 (level, active low, no
  pull) and a _DEP on GIO0 can replace the polling.

  The HID isn't SCSY0761, which the GPL S6SY761Touch drivers (TheMorc's,
  ntdevlabs') take with an I2cSerialBus and an interrupt: their INF must
  not pick this device up.
**/

        Device (TSC1)
        {
            Name (_HID, "S9TS0761")
            Name (_UID, 1)

            Name (_DSD, Package (2)
            {
                ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
                Package (8)
                {
                    Package (2) { "tlmm-base", 0x03400000 },
                    Package (2) { "touch-sda-pin", 31 },
                    Package (2) { "touch-scl-pin", 32 },
                    Package (2) { "touch-irq-pin", 120 },
                    Package (2) { "touch-address", 0x48 },
                    Package (2) { "pmic-sda-pin", 127 },
                    Package (2) { "pmic-scl-pin", 128 },
                    Package (2) { "pmic-address", 0x60 }
                }
            })

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }
