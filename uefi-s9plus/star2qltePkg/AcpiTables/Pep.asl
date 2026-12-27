/** @file
  Qualcomm's PEP for the S9+, stage 1: an include for DSDT.asl's
  Scope (\_SB) after Pmic.asl (Include ("Pep.asl")). qcpep850
  (qcpep.wd850, Snapdragon 850 set, Yoga C630 200.0.19.0) is Windows'
  power engine plug-in: it owns every clock, footswitch, bus vote and
  PMIC rail a device's driver asks for through PoFx, by the tables here.

  From Mu-Silicium's LG V35 (caymanslm) DSDT, whose PEP is Renegade's
  SDM845 PEP (edk2-msm), cut to what this DSDT has and the S9+ can do:

  - The core tables only, and the SMMUs' and GPU0's device tables
    (PepGfx.asl). No device here lists PEP0 in its _DEP except Smmu.asl's
    MMU1, so SDC2 (the boot disk), UFN0, GIO0 and TSC1 stay on what UEFI
    left on: the PEP never votes for anything it has no table for.
  - No processor tables: the V35's CPU idle states (UIDL), PCU, LMh,
    CPU DCVS (LDCV) and CPRh (CPRZ, which programs the CPU voltage
    controllers at 0x17DC0000) are left out, and the install sets the
    service's EnableProcessorManagement to 0 (the INF has 1).
    The CPUs then keep CpuPerfDxe's fixed OSM rows (silver 1766, gold
    1997 MHz) and WFI-only idle: the PEP taking the OSM over, with no
    thermal tables, would be worse than what UEFI set.
  - The rails are the V35's, which are PM8998 (A) and PM8005 (C) apart
    from PMI8998's BoB (B), gone; see PPPP. The panel's own supplies are
    the S2DOS05's (LDO1, LDO4, buck: on at hand-off), which the PEP can't
    reach and doesn't need to.

  Interrupts (GIC): TSENS 538-541, 37, 161, AOP's mailbox 421 (edge), the
  OSM's DCVS 64 and 65, and 613: the V35's, none used elsewhere here.
**/

        Device (PEP0)
        {
            Name (_HID, "QCOM0237")
            Name (_CID, "PNP0D80")

            Method (_CRS, 0, NotSerialized)
            {
                Return (ResourceTemplate ()
                {
                    Interrupt (ResourceConsumer, Level, ActiveHigh, ExclusiveAndWake) { 538 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, ExclusiveAndWake) { 540 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, ExclusiveAndWake) { 539 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, ExclusiveAndWake) { 541 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 37 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 161 }
                    Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 421 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 64 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 65 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 613 }
                })
            }

            // From here on the V35's tables, cut to the S9+ as noted
            Method (GEPT, 0, NotSerialized)
            {
                Name (BUFF, Buffer (0x04){})
                CreateByteField (BUFF, Zero, STAT)
                CreateWordField (BUFF, 0x02, DATA)
                DATA = One
                Return (DATA)
            }

            // SMEM (0x86000000, 2 MB), AOP's message RAM (0x0C300000),
            // TZ_WONCE (0x01FD4000) and the APCS IPC register: the same
            // addresses as in Lineage's DT
            Method (INTR, 0, NotSerialized)
            {
                Name (RBUF, Package ()
                {
                    0x02,
                    One,
                    0x03,
                    One,
                    0x06,
                    0x17911008,
                    One,
                    Zero,
                    0x86000000,
                    0x00200000,
                    Zero,
                    Zero,
                    0x0C300000,
                    0x1000,
                    Zero,
                    Zero,
                    0x01FD4000,
                    0x08,
                    Zero,
                    Zero,
                    0x1799000C,
                    Zero,
                    Zero,
                    Zero
                })
                Return (RBUF)
            }

            // The PEP finds its tables by name, reversed (CCGP: PGCC). CRTC
            // lists the core ones, STND the per-device ones; the V35 lists
            // some it doesn't have (SPTM, BSMD, PQMD), so missing ones are
            // skipped. Left out here: thermal (CTSN), PMI8998's battery
            // current limit (BCLH), the V35's discrete PMIC GPIO/MPP
            // supplies (DVMM), SDFR (PGSD), PRXY/STAT/GIO0 (PPMD) and the
            // debug UART (LDBG)
            Method (CRTC, 0, NotSerialized)
            {
                Return (CTRX)
            }

            Name (CTRX, Package ()
            {
                "CCGP",
                "CPGP",
                "VRDL",
                "SRDL"
            })

            // SMMD: MMU0 and MMU1 (Smmu.asl). DM0G-DM9G: GPU0 (PepGfx.asl)
            Method (STND, 0, NotSerialized)
            {
                Return (STNX)
            }

            Name (STNX, Package ()
            {
                "DMMS",
                "DM0G",
                "DM1G",
                "DM2G",
                "DM3G",
                "DM4G",
                "DM5G",
                "DM6G",
                "DM7G",
                "DM8G",
                "DM9G"
            })

            // The eight CPUs, as this DSDT names them (the V35 has them in
            // \_SB.SYSM.CLUS). Only used with processor management on
            Method (CTPM, 0, NotSerialized)
            {
                Name (CTPN, Package ()
                {
                    "CORE_TOPOLOGY",
                    0x08
                })
                Return (CTPN)
            }

            Name (CCFG, Package ()
            {
                Package ()
                {
                    "\\_SB.CPU0",
                    0x10
                },

                Package ()
                {
                    "\\_SB.CPU1",
                    0x11
                },

                Package ()
                {
                    "\\_SB.CPU2",
                    0x12
                },

                Package ()
                {
                    "\\_SB.CPU3",
                    0x13
                },

                Package ()
                {
                    "\\_SB.CPU4",
                    0x14
                },

                Package ()
                {
                    "\\_SB.CPU5",
                    0x15
                },

                Package ()
                {
                    "\\_SB.CPU6",
                    0x16
                },

                Package ()
                {
                    "\\_SB.CPU7",
                    0x17
                }
            })

            Method (PGCC, 0, NotSerialized)
            {
                Return (CCFG)
            }

            // RPMh's DRVs: HLOS (2) and display (9)
            Name (DRVC, Package ()
            {
                Package ()
                {
                    "HLOS_DRV",
                    0x02,
                    "/icb/arbiter"
                },

                Package ()
                {
                    "DISPLAY_DRV",
                    0x09,
                    "/icb/arbiter/display"
                }
            })

            Method (LDRV, 0, NotSerialized)
            {
                Return (DRVC)
            }

            Name (DCVS, Zero)

            Method (PGDS, 0, NotSerialized)
            {
                Return (DCVS)
            }

            // The PMIC rails the PEP may vote, through RPMh (cmd-db names
            // smpa*, ldoa*, vsa*, lnbclka*, rfclka*, smpc*) or qcpmic
            // (PM8998's divided clocks). The S9+'s cmd-db (Lineage's
            // debugfs) has every one of these; it has no bobb1, so
            // PMI8998's BUCK_BOOST1_B is gone from here, PRRP and NDRS
            Name (PPPP, Package ()
            {
                Package ()
                {
                    "PPP_RESOURCE_ID_SMPS1_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_SMPS2_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_SMPS3_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_SMPS4_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_SMPS5_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_SMPS6_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_SMPS7_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_SMPS9_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_SMPS1_C",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_SMPS2_C",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_SMPS3_C",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO1_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO2_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO3_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO4_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO5_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO6_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO7_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO8_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO9_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO10_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO11_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO12_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO13_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO14_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO15_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO16_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO17_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO18_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO19_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO20_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO21_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO22_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO23_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO24_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO25_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO26_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO27_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LDO28_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LVS1_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_LVS2_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_CXO_BUFFERS_BBCLK2_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_CXO_BUFFERS_BBCLK3_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_CXO_BUFFERS_RFCLK1_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_CXO_BUFFERS_RFCLK2_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_CXO_BUFFERS_RFCLK3_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_RPMH",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_CXO_BUFFERS_DIVCLK1_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_CXO_BUFFERS_DIVCLK2_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                },

                Package ()
                {
                    "PPP_RESOURCE_ID_CXO_BUFFERS_DIVCLK3_A",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF",
                    "PM_RESOURCE_SERVICE_INTERFACE_TYPE_PMIC_KMDF"
                }
            })

            Method (PPPM, 0, NotSerialized)
            {
                Return (PPPP)
            }

            Name (PRRP, Package ()
            {
                "PPP_RESOURCE_RANGE_INFO_SMPS_A",
                "PPP_RESOURCE_ID_SMPS1_A",
                "PPP_RESOURCE_ID_SMPS13_A",
                "PPP_RESOURCE_RANGE_INFO_SMPS_C",
                "PPP_RESOURCE_ID_SMPS1_C",
                "PPP_RESOURCE_ID_SMPS4_C",
                "PPP_RESOURCE_RANGE_INFO_LDO_A",
                "PPP_RESOURCE_ID_LDO1_A",
                "PPP_RESOURCE_ID_LDO28_A",
                "PPP_RESOURCE_RANGE_INFO_LVS_A",
                "PPP_RESOURCE_ID_LVS1_A",
                "PPP_RESOURCE_ID_LVS2_A",
                "PPP_RESOURCE_RANGE_INFO_CXO_BUFFERS_A",
                "PPP_RESOURCE_ID_CXO_BUFFERS_BBCLK2_A",
                "PPP_RESOURCE_ID_CXO_BUFFERS_DIVCLK3_A"
            })

            Method (PPRR, 0, NotSerialized)
            {
                Return (PRRP)
            }

            Name (FPDP, Zero)

            Method (FPMD, 0, NotSerialized)
            {
                Return (FPDP)
            }

            Name (PPPC, Zero)

            Method (PGPC, 0, NotSerialized)
            {
                Return (PPPC)
            }

            // PDC (wake) setup for the PEP's interrupts and the SPMI one
            // (GIC 513)
            Method (LPDC, 0, NotSerialized)
            {
                Return (NPDC)
            }

            Name (NPDC, Package ()
            {
                Package ()
                {
                    "INTERRUPT_CONFIG",
                    Package ()
                    {
                        Package ()
                        {
                            Zero,
                            0x021A,
                            Zero,
                            One
                        },

                        Package ()
                        {
                            One,
                            0x021B,
                            Zero,
                            One
                        },

                        Package ()
                        {
                            0x02,
                            0x021C,
                            Zero,
                            One
                        },

                        Package ()
                        {
                            0x03,
                            0x021D,
                            Zero,
                            One
                        },

                        Package ()
                        {
                            0x04,
                            0x0218,
                            Zero,
                            One
                        },

                        Package ()
                        {
                            0x05,
                            0x0219,
                            Zero,
                            One
                        },

                        Package ()
                        {
                            0x06,
                            0x0206,
                            Zero,
                            One
                        },

                        Package ()
                        {
                            0x07,
                            0x0207,
                            Zero,
                            One
                        },

                        Package ()
                        {
                            0x08,
                            0x0208,
                            Zero,
                            One,
                            0x08
                        },

                        Package ()
                        {
                            0x09,
                            0x0209,
                            Zero,
                            One,
                            0x08
                        },

                        Package ()
                        {
                            0x0A,
                            0x020A,
                            Zero,
                            One,
                            0x08
                        },

                        Package ()
                        {
                            0x0B,
                            0x020B,
                            Zero,
                            One,
                            0x08
                        },

                        Package ()
                        {
                            0x0C,
                            0x0201,
                            Zero,
                            0x04
                        }
                    }
                }
            })

            // CX and MX at nominal and XO on while the HLOS runs
            Method (LVDD, 0, NotSerialized)
            {
                Return (NVDD)
            }

            Name (NVDD, Package ()
            {
                Package ()
                {
                    "/arc/client/rail_cx",
                    "RAIL_VOLTAGE_LEVEL_NOMINAL"
                },

                Package ()
                {
                    "/arc/client/display/rail_cx",
                    "RAIL_VOLTAGE_LEVEL_OFF"
                },

                Package ()
                {
                    "/arc/client/rail_mx",
                    "RAIL_VOLTAGE_LEVEL_NOMINAL"
                },

                Package ()
                {
                    "/arc/client/display/rail_mx",
                    "RAIL_VOLTAGE_LEVEL_OFF"
                },

                Package ()
                {
                    "/arc/client/rail_xo",
                    "XO_LEVEL_ON"
                },

                Package ()
                {
                    "/arc/client/display/rail_xo",
                    "XO_LEVEL_CRYSTAL_OFF"
                }
            })

            // What the PEP holds from boot: CPU access to the config NoC
            // and the display's AHB clock (the V35 also votes BoB here)
            Method (LDRS, 0, NotSerialized)
            {
                Return (NDRS)
            }

            Name (NDRS, Package ()
            {
                "DEFAULT_RESOURCES",
                Package ()
                {
                    "OPTIMIZATION",
                    "CPU_CNOC_VOTE",
                    "BOOT",
                    Package ()
                    {
                        "RESOURCES",
                        Package ()
                        {
                            "BUSARB",
                            Package ()
                            {
                                0x03,
                                "ICBID_MASTER_APPSS_PROC",
                                "ICBID_SLAVE_CLK_CTL",
                                One,
                                One,
                                "SUPPRESSIBLE"
                            }
                        },

                        Package ()
                        {
                            "CLOCK",
                            Package ()
                            {
                                "gcc_disp_ahb_clk",
                                One
                            }
                        },

                        Package ()
                        {
                            "CLOCK",
                            Package ()
                            {
                                "gcc_disp_ahb_clk",
                                0x09,
                                0x08
                            }
                        },

                        Package ()
                        {
                            "CLOCK",
                            Package ()
                            {
                                "gcc_disp_ahb_clk",
                                0x09,
                                0x0C
                            }
                        }
                    }
                }
            })

            Method (PEPH, 0, NotSerialized)
            {
                Return (Package ()
                {
                    "ACPI\\VEN_QCOM&DEV_0237"
                })
            }

            // The SMMUs' clocks, and the GPU SMMU's footswitch (Smmu.asl's
            // MMU1 exists only with this PEP)
            Method (SMMD, 0, NotSerialized)
            {
                Return (SMMC)
            }

            Name (SMMC, Package ()
            {
                Package ()
                {
                    "DEVICE",
                    "\\_SB.MMU0",
                    Package ()
                    {
                        "COMPONENT",
                        Zero,
                        Package ()
                        {
                            "FSTATE",
                            Zero,
                            Package ()
                            {
                                "CLOCK",
                                Package ()
                                {
                                    "gcc_hlos1_vote_mmu_tcu_clk",
                                    One
                                }
                            }
                        },

                        Package ()
                        {
                            "FSTATE",
                            One,
                            Package ()
                            {
                                "CLOCK",
                                Package ()
                                {
                                    "gcc_hlos1_vote_mmu_tcu_clk",
                                    0x02
                                }
                            }
                        }
                    }
                },

                Package ()
                {
                    "DEVICE",
                    "\\_SB.MMU1",
                    Package ()
                    {
                        "COMPONENT",
                        Zero,
                        Package ()
                        {
                            "FSTATE",
                            Zero,
                            Package ()
                            {
                                "FOOTSWITCH",
                                Package ()
                                {
                                    "gcc_hlos1_vote_gpu_smmu_gds",
                                    One
                                }
                            },

                            Package ()
                            {
                                "CLOCK",
                                Package ()
                                {
                                    "gcc_hlos1_vote_gpu_smmu_clk",
                                    One
                                }
                            }
                        },

                        Package ()
                        {
                            "FSTATE",
                            One,
                            Package ()
                            {
                                "CLOCK",
                                Package ()
                                {
                                    "gcc_hlos1_vote_gpu_smmu_clk",
                                    0x02
                                }
                            },

                            Package ()
                            {
                                "FOOTSWITCH",
                                Package ()
                                {
                                    "gcc_hlos1_vote_gpu_smmu_gds",
                                    0x02
                                }
                            }
                        }
                    }
                }
            })

            Include ("PepGfx.asl")
        }
