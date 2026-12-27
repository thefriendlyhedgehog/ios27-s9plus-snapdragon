/** @file
  The S9+'s SMMUs for Windows: an include for DSDT.asl's Scope (\_SB)
  (Include ("Smmu.asl")). The two SMMUs and their IOMMU interfaces, which
  the GPU's _DEP names first: MMU0/IMM0 for the apps SMMU (the MMU-500 at
  0x15000000 in front of display, video, camera, the DSPs, crypto, QUP and
  the rest) and MMU1/IMM1 for the GPU's own SMMU at 0x05040000.

  From Renegade's SDM845 ASL (edk2-msm, Silicon/Qualcomm/sdm845/AcpiTables/
  HoyaSmmu.asl, the same as Mu-Silicium's LG V35 DSDT), checked against
  Lineage's DT (hwinfo/running.dts): apps-smmu@0x15000000 (0x80000) has
  its context interrupts on SPIs 96-118, 181-192 and 315-343 (GIC 128-150,
  213-224, 347-375), arm,smmu-kgsl@5040000 (0x10000) on SPIs 364-371 (GIC
  396-403). The stream IDs the drivers' INFs program (MDP 0x880/0xC80,
  video 0x10A0, GPU 0-5, ...) are the DT's. Napali's IORT has the same
  two SMMUs, bases and interrupts. Drivers from the Snapdragon 850 set
  (Yoga C630, 200.0.19.0): qcsmmu850 (QCOM0212) and qciommu850
  (QCOM030B), installed with pnputil.

  The SD card's stream (0xA0) and USB's (0x740) aren't the drivers': the
  boot firmware matched SD's (Lineage's DT gives SD and UFS no iommus
  either; the apps SMMU is qcom,skip-init) and UsbStartDxe points USB's at
  the same S2CR. Samsung's hypervisor sits in front of the apps SMMU's
  global registers (a bypass S2CR reads back as fault), as on every
  Snapdragon 845 phone with Qualcomm's hypervisor, Renegade's included.

  Differences from Renegade: no _SUB (the INFs match the bare IDs, and
  this DSDT has no PSUB). MMU0 waits for MMU1 only once the PEP exists.
  MMU1 is there only with the PEP (\_SB.PEP0, Pep.asl): the PEP turns on
  its footswitch and clock (gcc_hlos1_vote_gpu_smmu_gds and _clk, from
  Renegade's HoyaSmmu_resources.asl, which the PEP's tables need); UEFI
  leaves them off, and the driver would touch its registers unclocked.
  IMM1 goes with it.
**/

        External (\_SB.PEP0, DeviceObj)

        // The apps SMMU (a-TCU). The second range is Qualcomm's "TLBI HW
        // spinlock", a TCSR mutex (lock 6 of qcom,ipc-spinlock@1f40000).
        // One interrupt per non-secure context
        // bank the driver hands out (0-42), edge as in Qualcomm's tables and
        // the IORT
        Device (MMU0)
        {
            Name (_HID, "QCOM0212")
            Name (_UID, 0)

            Method (_DEP, 0, NotSerialized)
            {
                If (CondRefOf (\_SB.PEP0)) { Return (Package (1) { \_SB.MMU1 }) }
                Return (Package (0) {})
            }

            Method (_CRS, 0, NotSerialized)
            {
                Return (ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x15000000, 0x0007FFB8)
                    Memory32Fixed (ReadWrite, 0x01F46000, 0x00000004)
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 128 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 129 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 130 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 131 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 132 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 133 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 134 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 135 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 136 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 137 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 138 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 139 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 140 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 141 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 142 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 143 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 144 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 145 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 146 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 147 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 148 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 149 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 150 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 213 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 214 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 215 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 216 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 217 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 218 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 219 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 220 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 221 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 222 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 223 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 224 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 347 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 348 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 349 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 350 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 351 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 352 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 353 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 354 }
                })
            }
        }

        // The GPU's SMMU (g-TCU), its eight context banks
        Device (MMU1)
        {
            Name (_HID, "QCOM0212")
            Name (_UID, 1)

            Method (_DEP, 0, NotSerialized)
            {
                If (CondRefOf (\_SB.PEP0)) { Return (Package (1) { \_SB.PEP0 }) }
                Return (Package (0) {})
            }

            Method (_CRS, 0, NotSerialized)
            {
                Return (ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x05040000, 0x00010000)
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 396 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 397 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 398 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 399 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 400 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 401 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 402 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 403 }
                })
            }

            Method (_STA, 0, NotSerialized)
            {
                If (CondRefOf (\_SB.PEP0)) { Return (0x0F) }
                Return (0)
            }
        }

        // The IOMMU interfaces clients map through, one per SMMU (_UID
        // matches): qciommu850 takes the stream groups from its INF and
        // the SMMU from the driver above
        Device (IMM0)
        {
            Name (_HID, "QCOM030B")
            Name (_UID, 0)
        }

        Device (IMM1)
        {
            Name (_HID, "QCOM030B")
            Name (_UID, 1)

            Method (_STA, 0, NotSerialized)
            {
                If (CondRefOf (\_SB.PEP0)) { Return (0x0F) }
                Return (0)
            }
        }
