/** @file
  TrustZone and the subsystem loader for Windows: SCM, TrEE and PIL, which
  the GPU (GPU0, qcdx850) has in its _DEP. An include for DSDT.asl's
  Scope (\_SB) (Include ("Subsys.asl")).

  From Renegade's SDM845 tables (edk2-msm, Silicon/Qualcomm/sdm845/
  AcpiTables: SCM.asl for SCM0 and TREE, win_mproc.asl for PILC), for
  the Snapdragon 850 drivers qcscm850 (QCOM0214), QcTrEE850 (QCOM02BB) and
  qcpil850 (QCOM023B). None of them has resources: they talk to TrustZone
  through SMCs, which the S9+'s TrustZone (Samsung's build of Qualcomm's
  QSEE) answers as Qualcomm's does: mainline Linux on the S9+ loads the
  ADSP and the GPU's zap shader through the same PAS calls. No _SUB:
  Renegade aliases \_SB.PSUB, a platform subsystem ID we don't have, and
  the INFs match the bare hardware IDs.

  Renegade's globals, which Qualcomm's (and Renegade's) UEFI patches at
  boot, are constants here, for the S9+'s memory as its DT has it
  (hwinfo/running.dts) and MemoryMapLib reserves it:

  - TREE's carveout (TCMA, TCML): Renegade's map has it as "TGCM" at
    0x8AB00000 (mainline's qseecom_mem), but on the S9+ that's inside
    Samsung's larger TZ apps region (qseecom@86d00000, secapp-region,
    0x86D00000-0x8B4FFFFF). It's the first 20 MB (the reference's length)
    of Samsung's own QSEECOM pool instead, qseecom_region at 0x99C00000,
    which Android shares with TrustZone and MemoryMapLib reserves
    ("Samsung Reserved 7"). TPMA and TDTV as Renegade sets them: fTPM,
    in its own app.
  - PILC's ACPO, the modem's MBA load address: the S9+'s pil_mba_region,
    0x96500000 (2 MB), where Qualcomm's layout has it too. Nothing loads
    the modem on Windows here.

  PIL's other memory comes from its INF (the device's registry), not from
  here: windows-s9plus/README.md says what the S9+ needs there.
**/

        // Secure Channel Manager: SMCs to TrustZone and its apps
        Device (SCM0)
        {
            Name (_HID, "QCOM0214")
            Name (_UID, 0)

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        // Trusted Execution Environment: secure services (fTPM, UEFI
        // variables, DRM) on top of SCM
        Device (TREE)
        {
            Name (_HID, "QCOM02BB")
            Name (_UID, 0)

            // TPM as its own app (TPMA), TPM type "fTPM" (TDTV), the
            // carveout's address (TCMA) and length (TCML)
            Method (IMPT, 0, NotSerialized)
            {
                Return (Package (1)
                {
                    Package (4) { 0x00000001, 0x6654504D, 0x99C00000, 0x01400000 }
                })
            }

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        // Peripheral Image Loader: authenticates and starts the
        // subsystems' firmware (and the GPU's zap shader) through
        // TrustZone. PILX names the methods it calls, each spelled
        // backwards ("OPCA" is ACPO)
        Device (PILC)
        {
            Name (_HID, "QCOM023B")

            Method (PILX, 0, NotSerialized)
            {
                Return (Package (1) { "OPCA" })
            }

            // ACPI override of the MBA's address and length
            Method (ACPO, 0, NotSerialized)
            {
                Return (Package (1)
                {
                    Package (3)
                    {
                        0x96500000,
                        0x00200000,
                        ToUUID ("BA58766D-ABF2-4402-88D7-90AB243F6C77")
                    }
                })
            }

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }
