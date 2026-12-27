/** @file
  The S9+'s PMICs for Windows: an include for DSDT.asl's Scope (\_SB)
  (Include ("Pmic.asl")). The devices the GPU's _DEP and the PEP need
  first: the SPMI bus, the PMIC driver above it, RPEN, and GLINK.

  From Mu-Silicium's LG V35 (caymanslm) DSDT, a full Snapdragon 845
  reference DSDT, checked against Lineage's DT (hwinfo/running.dts).
  Drivers from the Snapdragon 850 set (Yoga C630, 200.0.19.0): qcspmi850
  (SPMI), qcpmic850 (PMIC; both boot start), qcrpen850 (RPEN) and
  qcglink850 (GLNK), installed with pnputil.

  The S9+ has PM8998 (SPMI slaves 0 and 1) and PM8005 (4 and 5), and no
  PMI8998 (2 and 3): Samsung's MAX77705 charges instead. The V35 has all
  three, and PMIC's PMCF lists them by index, A, B and C, which the PEP's
  rail names use (LDO5_A, SMPS1_C), so PMCF keeps PMI8998's slot: its
  slaves have no peripherals on the S9+, so qcpmic finds no revision
  there and no PMIC.

  None of these has a _DEP on the PEP, and qcspmi, qcpmic and qcrpen use
  no clocks or rails of their own: the SPMI arbiter runs from what the
  boot firmware left on, as Linux's does.
**/

        // The SPMI arbiter (qcom,spmi@c440000, PMIC arbiter v5): core
        // 0x0C440000, channels 0x0C600000, observer 0x0E600000, interrupts
        // 0x0E700000 and config 0x0C40A000, all inside this one range.
        // EE 0, channel 0, as in Lineage's DT. CONF is the V35's, the
        // SoC's arbiter layout (base and size at bytes 0x12-0x19)
        Device (SPMI)
        {
            Name (_HID, "QCOM0216")
            Name (_CID, "PNP0CA2")
            Name (_UID, 1)
            Name (_CCA, 0)

            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x0C400000, 0x02800000)
                })
                Return (RBUF)
            }

            Method (CONF, 0, NotSerialized)
            {
                Return (Buffer (0x1A)
                {
                    0x00, 0x01, 0x01, 0x01, 0xFF, 0x00, 0x02, 0x00,
                    0x0A, 0x07, 0x04, 0x07, 0x01, 0xFF, 0x10, 0x01,
                    0x00, 0x01, 0x0C, 0x40, 0x00, 0x00, 0x02, 0x80,
                    0x00, 0x00
                })
            }

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        // PMCF: the PMIC count, then each PMIC's two SPMI slaves. Index 1
        // (PMI8998, slaves 2 and 3) is absent on the S9+; see above
        Device (PMIC)
        {
            Name (_DEP, Package (1) { \_SB.SPMI })
            Name (_HID, "QCOM0266")
            Name (_CID, "PNP0CA3")

            Method (PMCF, 0, NotSerialized)
            {
                Name (CFG0, Package (4)
                {
                    3,
                    Package (2) { 0, 1 },   // PM8998
                    Package (2) { 2, 3 },   // PMI8998's slot, nothing there
                    Package (2) { 4, 5 }    // PM8005
                })
                Return (CFG0)
            }

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        // Qualcomm's "Reset Power Error Notifier": no resources
        Device (RPEN)
        {
            Name (_HID, "QCOM026D")

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        // GLINK over SMEM (0x86000000, 2 MB, as on the reference and in
        // Lineage's DT) to the modem, ADSP, SLPI and CDSP. Its other
        // addresses are in qcglink850's INF (TCSR mutexes 0x01F40000,
        // TZ_WONCE 0x01FD4000, APCS IPC 0x1799000C). The interrupts are
        // the V35's, which match Lineage's DT where it has them (modem
        // GIC 481, ADSP 188, SLPI 202). No subsystem is running when
        // Windows starts, so GLINK only sets up its side
        Device (GLNK)
        {
            Name (_DEP, Package (1) { \_SB.RPEN })
            Name (_HID, "QCOM02F9")
            Name (_UID, 0)

            Method (_CRS, 0, NotSerialized)
            {
                Name (RBUF, ResourceTemplate ()
                {
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 483 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 190 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 204 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 608 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 481 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 188 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 202 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 606 }
                })
                Return (RBUF)
            }

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }
