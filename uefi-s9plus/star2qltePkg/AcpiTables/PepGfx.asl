/** @file
  The PEP's tables for GPU0 (the Adreno 630 and the display, qcdx850):
  an include for Pep.asl's Device (PEP0). Renegade's graphics_resources
  (edk2-msm), as in Mu-Silicium's LG V35 DSDT: ten components (G0MD-G9MD,
  listed in STND as DM0G-DM9G), 515 clock settings, 62 footswitch
  settings, 676 bus votes. Nothing uses them until GPU0 exists.

  The rails are the S9+'s too (Lineage's DT): LDO1 (0.88 V, DSI PHYs),
  LDO26 (1.2 V, DSI), LDO14 (1.88 V, the panel's I/O), SMPS6 (MX) and,
  for DisplayPort, LDO24. Taken out, as the V35's own panel wiring: the
  WLED backlight steps (PMI8998's, IOCTL_PM_WLED_MODULE_ENABLE) and the
  TLMM GPIO steps (pin 10 driven with the MDSS, pin 38 with DisplayPort):
  on the S9+ pin 10 is the panel's TE input, and its reset is pin 6
  (windows-s9plus/gpu/panel-s6e3ha8.xml). The pixel and byte clock rates
  in the PSTATE sets are still the V35 panel's, to be matched to the
  S6E3HA8's.
**/

            Method (GPMD, 0, NotSerialized)
            {
                Name (LIST, Package ()
                {
                    "METHOD_LIST",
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
                Return (LIST)
            }

            Method (G0MD, 0, NotSerialized)
            {
                Name (GPCC, Package ()
                {
                    Package ()
                    {
                        "DEVICE",
                        "\\_SB.GPU0",
                        Package ()
                        {
                            "COMPONENT",
                            Zero,
                            Package ()
                            {
                                "FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "FSTATE",
                                One,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "PSTATE_SAVE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x03,
                                            0x0C
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x04,
                                            0x2A
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x04
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "phy_refgen_south",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO1_A",
                                            One,
                                            Zero,
                                            Zero,
                                            Zero,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO26_A",
                                            One,
                                            Zero,
                                            Zero,
                                            Zero,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO14_A",
                                            One,
                                            Zero,
                                            Zero,
                                            Zero,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_SMPS6_A",
                                            0x02,
                                            Zero,
                                            Zero,
                                            Zero,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },



                                    Package ()
                                    {
                                        "NPARESOURCE",
                                        Package ()
                                        {
                                            Zero,
                                            "/arc/client/rail_cx",
                                            0x40
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "EXIT",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            One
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
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_RESTORE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x03,
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO1_A",
                                            One,
                                            0x000D6D80,
                                            One,
                                            0x07,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO26_A",
                                            One,
                                            0x00124F80,
                                            One,
                                            0x07,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO14_A",
                                            One,
                                            0x001CAFC0,
                                            One,
                                            0x07,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_SMPS6_A",
                                            0x02,
                                            0x000C3500,
                                            One,
                                            0x07,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },



                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "phy_refgen_south",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "NPARESOURCE",
                                        Package ()
                                        {
                                            One,
                                            "/arc/client/rail_cx",
                                            0x40
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "INIT_FSTATE",
                                One
                            },

                            Package ()
                            {
                                "PRELOAD_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "ABANDON_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                Zero,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                One,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            One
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
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            0x02
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x02,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_intf_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_intf_clk",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_intf_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_intf_clk",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_intf_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_intf_clk",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_intf_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_intf_clk",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_intf_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_intf_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x03,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x19A14780,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x11C31E80,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x18964020,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x11C31E80,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x14810600,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x11E1A300,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x10642AC0,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0BEBC200,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0A37CADB,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x09D5B340,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x08,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x08F0D180,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x09,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x05F5E100,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0A,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x051BD4B0,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0B,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0124F800,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0C,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            Zero,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x04
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x04
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x04
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x04,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000031A4A9F80,
                                            0x000000031A4A9F80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000031A4A9F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x0000000302731B80,
                                            0x0000000302731B80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000302731B80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002EA9B9780,
                                            0x00000002EA9B9780
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002EA9B9780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002D2C41380,
                                            0x00000002D2C41380
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002D2C41380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002BAEC8F80,
                                            0x00000002BAEC8F80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002BAEC8F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002A3150B80,
                                            0x00000002A3150B80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002A3150B80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000028B3D8780,
                                            0x000000028B3D8780
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000028B3D8780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x0000000273660380,
                                            0x0000000273660380
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000273660380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x08,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000025B8E7F80,
                                            0x000000025B8E7F80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000025B8E7F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x09,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000023C346000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000023C346000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000002245CDC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002245CDC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000020C855800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000020C855800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001F4ADD400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001F4ADD400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001DCD65000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001DCD65000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001C4FECC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001C4FECC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001AD274800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001AD274800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x10,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001954FC400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001954FC400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x11,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000017D784000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000017D784000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x12,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x0000000165A0BC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000165A0BC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x13,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000014DC93800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000014DC93800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x14,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x0000000135F1B400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000135F1B400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x15,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000011E1A3000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000011E1A3000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x16,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000010642AC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000010642AC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x17,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0xEE6B2800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xEE6B2800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x18,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0xD693A400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xD693A400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x19,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0xBEBC2000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xBEBC2000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000001F4ADD400,
                                            0xA6E49C00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xA6E49C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000001AD274800,
                                            0x8F0D1800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x8F0D1800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x0000000165A0BC00,
                                            0x77359400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x77359400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x5F5E1000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x5F5E1000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x59682F00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x59682F00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x53724E00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x53724E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x20,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x4D7C6D00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x4D7C6D00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x21,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x47868C00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x47868C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x22,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x4190AB00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x4190AB00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x23,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x3B9ACA00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x3B9ACA00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x24,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x35A4E900
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x35A4E900
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x25,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x2FAF0800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x2FAF0800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x26,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x29B92700
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x29B92700
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x27,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x23C34600
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x23C34600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x28,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x1DCD6500
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x1DCD6500
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x29,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x17D78400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x17D78400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            Zero,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x1C
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x1C
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x1C
                                }
                            }
                        }
                    }
                })
                Return (GPCC)
            }

            Method (G1MD, 0, NotSerialized)
            {
                Name (GPCC, Package ()
                {
                    Package ()
                    {
                        "DEVICE",
                        "\\_SB.GPU0",
                        Package ()
                        {
                            "COMPONENT",
                            One,
                            Package ()
                            {
                                "FSTATE",
                                Zero,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            One,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gpu_cc_cxo_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gpu_cc_cx_gmu_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_gpu_memnoc_gfx_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gpu_cc_gx_gfx3d_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gpu_cc_cx_gmu_clk",
                                            0x03,
                                            0x0BEBC200,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_GFX3D",
                                            "ICBID_SLAVE_EBI1",
                                            One,
                                            Zero
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "FSTATE",
                                One,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gpu_cc_gx_gfx3d_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_gpu_memnoc_gfx_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gpu_cc_cx_gmu_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gpu_cc_cxo_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            One,
                                            0x02
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "FSTATE",
                                0x02,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_GFX3D",
                                            "ICBID_SLAVE_EBI1",
                                            Zero,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gpu_cc_gx_gfx3d_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_gpu_memnoc_gfx_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gpu_cc_cx_gmu_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gpu_cc_cxo_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            One,
                                            0x02
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "INIT_FSTATE",
                                One
                            },

                            Package ()
                            {
                                "PRELOAD_FSTATE",
                                One
                            },

                            Package ()
                            {
                                "ABANDON_FSTATE",
                                One
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                Zero,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            One,
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "DELAY",
                                        Package ()
                                        {
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            One,
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                One,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "cx_gdsc",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "cx_gdsc",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x02,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    One
                                }
                            }
                        }
                    }
                })
                Return (GPCC)
            }

            Method (G2MD, 0, NotSerialized)
            {
                Name (GPCC, Package ()
                {
                    Package ()
                    {
                        "DEVICE",
                        "\\_SB.GPU0",
                        Package ()
                        {
                            "COMPONENT",
                            0x02,
                            Package ()
                            {
                                "FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "FSTATE",
                                One,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "PSTATE_SAVE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x0C
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x03,
                                            0x31
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "EXIT",
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_RESTORE"
                                    }
                                }
                            },

                            Package ()
                            {
                                "FSTATE",
                                0x02,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "PSTATE_SAVE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x0C
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x03,
                                            0x31
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "EXIT",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            One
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
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_RESTORE"
                                    }
                                }
                            },

                            Package ()
                            {
                                "INIT_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "PRELOAD_FSTATE",
                                0x02
                            },

                            Package ()
                            {
                                "ABANDON_FSTATE",
                                0x02
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                Zero,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                One,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            One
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
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            0x02
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x02,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x19A14780,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x11C31E80,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x18964020,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x11C31E80,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x14810600,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x11E1A300,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x10642AC0,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0BEBC200,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0A37CADB,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x09D5B340,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x08,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x08F0D180,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x09,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x05F5E100,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0A,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x051BD4B0,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0B,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0124F800,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0C,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            Zero,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x08
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x08
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x08
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x03,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000031A4A9F80,
                                            0x000000031A4A9F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000302731B80,
                                            0x0000000302731B80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002EA9B9780,
                                            0x00000002EA9B9780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002D2C41380,
                                            0x00000002D2C41380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002BAEC8F80,
                                            0x00000002BAEC8F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002A3150B80,
                                            0x00000002A3150B80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000028B3D8780,
                                            0x000000028B3D8780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000273660380,
                                            0x0000000273660380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x08,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000025B8E7F80,
                                            0x000000025B8E7F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x09,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000243B6FB80,
                                            0x0000000243B6FB80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000022BDF7780,
                                            0x000000022BDF7780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000021407F380,
                                            0x000000021407F380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001FC306F80,
                                            0x00000001FC306F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001E458EB80,
                                            0x00000001E458EB80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001CC816780,
                                            0x00000001CC816780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001B4A9E380,
                                            0x00000001B4A9E380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x10,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000019CD25F80,
                                            0x000000019CD25F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x11,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000184FADB80,
                                            0x0000000184FADB80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x12,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000016D235780,
                                            0x000000016D235780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x13,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001554BD380,
                                            0x00000001554BD380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x14,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000013D744F80,
                                            0x000000013D744F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x15,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001259CCB80,
                                            0x00000001259CCB80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x16,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000010DC54780,
                                            0x000000010DC54780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x17,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0xF5EDC380,
                                            0xF5EDC380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x18,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0xDE163F80,
                                            0xDE163F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x19,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0xC63EBB80,
                                            0xC63EBB80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0xAE673780,
                                            0xAE673780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x968FB380,
                                            0x968FB380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x8F0D1800,
                                            0x8F0D1800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x89173700,
                                            0x89173700
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x83215600,
                                            0x83215600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x7D2B7500,
                                            0x7D2B7500
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x20,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x77359400,
                                            0x77359400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x21,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x713FB300,
                                            0x713FB300
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x22,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x6B49D200,
                                            0x6B49D200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x23,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x6553F100,
                                            0x6553F100
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x24,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x5F5E1000,
                                            0x5F5E1000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x25,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x59682F00,
                                            0x59682F00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x26,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x53724E00,
                                            0x53724E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x27,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x4D7C6D00,
                                            0x4D7C6D00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x28,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x47868C00,
                                            0x47868C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x29,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x4190AB00,
                                            0x4190AB00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x3B9ACA00,
                                            0x3B9ACA00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x35A4E900,
                                            0x35A4E900
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x2FAF0800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x29B92700,
                                            0x29B92700
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x23C34600,
                                            0x23C34600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x1DCD6500,
                                            0x1DCD6500
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x30,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            0x17D78400,
                                            0x17D78400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x31,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_EBI1",
                                            Zero,
                                            Zero
                                        }
                                    }
                                }
                            }
                        }
                    }
                })
                Return (GPCC)
            }

            Method (G3MD, 0, NotSerialized)
            {
                Name (GPCC, Package ()
                {
                    Package ()
                    {
                        "DEVICE",
                        "\\_SB.GPU0",
                        Package ()
                        {
                            "COMPONENT",
                            0x03,
                            Package ()
                            {
                                "FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "FSTATE",
                                One,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "PSTATE_SAVE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x07
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x03,
                                            0x31
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "EXIT",
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_RESTORE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x04
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "FSTATE",
                                0x02,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "PSTATE_SAVE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x07
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x03,
                                            0x31
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "EXIT",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            One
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
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_RESTORE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x04
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "INIT_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "PRELOAD_FSTATE",
                                0x02
                            },

                            Package ()
                            {
                                "ABANDON_FSTATE",
                                0x02
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                Zero,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                One,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            One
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
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            0x02
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x02,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            0x03,
                                            0x19A14780,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x11C31E80,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            0x03,
                                            0x18964020,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x11C31E80,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            0x03,
                                            0x14810600,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            0x03,
                                            0x11E1A300,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            0x03,
                                            0x0A37CADB,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            0x03,
                                            0x09D5B340,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            0x03,
                                            0x0124F800,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rot_clk",
                                            0x03,
                                            Zero,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x05
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x05
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x05
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x03,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000031A4A9F80,
                                            0x000000031A4A9F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000302731B80,
                                            0x0000000302731B80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002EA9B9780,
                                            0x00000002EA9B9780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002D2C41380,
                                            0x00000002D2C41380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002BAEC8F80,
                                            0x00000002BAEC8F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002A3150B80,
                                            0x00000002A3150B80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000028B3D8780,
                                            0x000000028B3D8780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000273660380,
                                            0x0000000273660380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x08,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000025B8E7F80,
                                            0x000000025B8E7F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x09,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000243B6FB80,
                                            0x0000000243B6FB80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000022BDF7780,
                                            0x000000022BDF7780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000021407F380,
                                            0x000000021407F380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001FC306F80,
                                            0x00000001FC306F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001E458EB80,
                                            0x00000001E458EB80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001CC816780,
                                            0x00000001CC816780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001B4A9E380,
                                            0x00000001B4A9E380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x10,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000019CD25F80,
                                            0x000000019CD25F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x11,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000184FADB80,
                                            0x0000000184FADB80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x12,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000016D235780,
                                            0x000000016D235780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x13,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001554BD380,
                                            0x00000001554BD380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x14,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000013D744F80,
                                            0x000000013D744F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x15,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001259CCB80,
                                            0x00000001259CCB80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x16,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000010DC54780,
                                            0x000000010DC54780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x17,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0xF5EDC380,
                                            0xF5EDC380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x18,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0xDE163F80,
                                            0xDE163F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x19,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0xC63EBB80,
                                            0xC63EBB80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0xAE673780,
                                            0xAE673780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x968FB380,
                                            0x968FB380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x8F0D1800,
                                            0x8F0D1800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x89173700,
                                            0x89173700
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x83215600,
                                            0x83215600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x7D2B7500,
                                            0x7D2B7500
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x20,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x77359400,
                                            0x77359400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x21,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x713FB300,
                                            0x713FB300
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x22,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x6B49D200,
                                            0x6B49D200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x23,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x6553F100,
                                            0x6553F100
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x24,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x5F5E1000,
                                            0x5F5E1000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x25,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x59682F00,
                                            0x59682F00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x26,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x53724E00,
                                            0x53724E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x27,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x4D7C6D00,
                                            0x4D7C6D00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x28,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x47868C00,
                                            0x47868C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x29,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x4190AB00,
                                            0x4190AB00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x3B9ACA00,
                                            0x3B9ACA00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x35A4E900,
                                            0x35A4E900
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x2FAF0800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x29B92700,
                                            0x29B92700
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x23C34600,
                                            0x23C34600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x1DCD6500,
                                            0x1DCD6500
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x30,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            0x17D78400,
                                            0x17D78400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x31,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP1",
                                            "ICBID_SLAVE_EBI1",
                                            Zero,
                                            Zero
                                        }
                                    }
                                }
                            }
                        }
                    }
                })
                Return (GPCC)
            }

            Method (G4MD, 0, NotSerialized)
            {
                Name (GPCC, Package ()
                {
                    Package ()
                    {
                        "DEVICE",
                        "\\_SB.GPU0",
                        Package ()
                        {
                            "COMPONENT",
                            0x04,
                            Package ()
                            {
                                "FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "FSTATE",
                                One,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "EXIT",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            One
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "FSTATE",
                                0x02,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "PSTATE_SAVE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x06
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x03,
                                            0x6E
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x04
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x04
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "venus_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_xo_clk",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "EXIT",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_xo_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "venus_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            Zero,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x09,
                                            0x12
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x09,
                                            0x12
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x09,
                                            0x12
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x09,
                                            0x14
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x09,
                                            0x14
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x09,
                                            0x14
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_RESTORE"
                                    }
                                }
                            },

                            Package ()
                            {
                                "INIT_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "PRELOAD_FSTATE",
                                0x02
                            },

                            Package ()
                            {
                                "ABANDON_FSTATE",
                                0x02
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                Zero,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "DELAY",
                                        Package ()
                                        {
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x0B
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    One
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                One,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_xo_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "venus_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x03
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x04
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x04
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "venus_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_xo_clk",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    One
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x02,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x1FC4EF40,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x1FC4EF40,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x1FC4EF40,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x11E1A300,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x1A76E700,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x1A76E700,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x1A76E700,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x11E1A300,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x16A65700,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x16A65700,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x16A65700,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x08F0D180,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x1312D000,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x1312D000,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x1312D000,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x08F0D180,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x0BEBC200,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x0BEBC200,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x0BEBC200,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x05F5E100,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x05F5E100,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x05F5E100,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            Zero,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            Zero,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            Zero,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x04
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x04
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x04
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x03,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000051F4D5C00,
                                            0x000000051F4D5C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000513619A00,
                                            0x0000000513619A00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000050775D800,
                                            0x000000050775D800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004FB8A1600,
                                            0x00000004FB8A1600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004EF9E5400,
                                            0x00000004EF9E5400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004E3B29200,
                                            0x00000004E3B29200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004D7C6D000,
                                            0x00000004D7C6D000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004CBDB0E00,
                                            0x00000004CBDB0E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x08,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004BFEF4C00,
                                            0x00000004BFEF4C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x09,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004B4038A00,
                                            0x00000004B4038A00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004A817C800,
                                            0x00000004A817C800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000049C2C0600,
                                            0x000000049C2C0600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000490404400,
                                            0x0000000490404400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000484548200,
                                            0x0000000484548200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000047868C000,
                                            0x000000047868C000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000046C7CFE00,
                                            0x000000046C7CFE00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x10,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000460913C00,
                                            0x0000000460913C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x11,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000454A57A00,
                                            0x0000000454A57A00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x12,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000448B9B800,
                                            0x0000000448B9B800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x13,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000043CCDF600,
                                            0x000000043CCDF600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x14,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000430E23400,
                                            0x0000000430E23400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x15,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000424F67200,
                                            0x0000000424F67200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x16,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004190AB000,
                                            0x00000004190AB000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x17,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000040D1EEE00,
                                            0x000000040D1EEE00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x18,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000401332C00,
                                            0x0000000401332C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x19,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003F5476A00,
                                            0x00000003F5476A00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003E95BA800,
                                            0x00000003E95BA800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003DD6FE600,
                                            0x00000003DD6FE600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003D1842400,
                                            0x00000003D1842400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003C5986200,
                                            0x00000003C5986200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003B9ACA000,
                                            0x00000003B9ACA000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003ADC0DE00,
                                            0x00000003ADC0DE00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x20,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003A1D51C00,
                                            0x00000003A1D51C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x21,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000395E95A00,
                                            0x0000000395E95A00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x22,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000389FD9800,
                                            0x0000000389FD9800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x23,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000037E11D600,
                                            0x000000037E11D600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x24,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000372261400,
                                            0x0000000372261400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x25,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003663A5200,
                                            0x00000003663A5200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x26,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000035A4E9000,
                                            0x000000035A4E9000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x27,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000034E62CE00,
                                            0x000000034E62CE00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x28,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000342770C00,
                                            0x0000000342770C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x29,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003368B4A00,
                                            0x00000003368B4A00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000032A9F8800,
                                            0x000000032A9F8800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000031EB3C600,
                                            0x000000031EB3C600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000312C80400,
                                            0x0000000312C80400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000306DC4200,
                                            0x0000000306DC4200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002FAF08000,
                                            0x00000002FAF08000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002EF04BE00,
                                            0x00000002EF04BE00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x30,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002E318FC00,
                                            0x00000002E318FC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x31,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002D72D3A00,
                                            0x00000002D72D3A00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x32,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002CB417800,
                                            0x00000002CB417800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x33,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002BF55B600,
                                            0x00000002BF55B600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x34,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002B369F400,
                                            0x00000002B369F400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x35,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002A77E3200,
                                            0x00000002A77E3200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x36,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000029B927000,
                                            0x000000029B927000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x37,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000028FA6AE00,
                                            0x000000028FA6AE00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x38,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000283BAEC00,
                                            0x0000000283BAEC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x39,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000277CF2A00,
                                            0x0000000277CF2A00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000026BE36800,
                                            0x000000026BE36800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000025FF7A600,
                                            0x000000025FF7A600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002540BE400,
                                            0x00000002540BE400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000248202200,
                                            0x0000000248202200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000023C346000,
                                            0x000000023C346000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000230489E00,
                                            0x0000000230489E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x40,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002245CDC00,
                                            0x00000002245CDC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x41,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000218711A00,
                                            0x0000000218711A00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x42,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000020C855800,
                                            0x000000020C855800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x43,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000200999600,
                                            0x0000000200999600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x44,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001F4ADD400,
                                            0x00000001F4ADD400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x45,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001E8C21200,
                                            0x00000001E8C21200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x46,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001DCD65000,
                                            0x00000001DCD65000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x47,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001D0EA8E00,
                                            0x00000001D0EA8E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x48,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001C4FECC00,
                                            0x00000001C4FECC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x49,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001B9130A00,
                                            0x00000001B9130A00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001AD274800,
                                            0x00000001AD274800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001A13B8600,
                                            0x00000001A13B8600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001954FC400,
                                            0x00000001954FC400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000189640200,
                                            0x0000000189640200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000017D784000,
                                            0x000000017D784000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001718C7E00,
                                            0x00000001718C7E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x50,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000165A0BC00,
                                            0x0000000165A0BC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x51,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000159B4FA00,
                                            0x0000000159B4FA00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x52,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000014DC93800,
                                            0x000000014DC93800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x53,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000141DD7600,
                                            0x0000000141DD7600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x54,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000135F1B400,
                                            0x0000000135F1B400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x55,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000012A05F200,
                                            0x000000012A05F200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x56,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000011E1A3000,
                                            0x000000011E1A3000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x57,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001122E6E00,
                                            0x00000001122E6E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x58,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000010642AC00,
                                            0x000000010642AC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x59,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0xFA56EA00,
                                            0xFA56EA00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0xEE6B2800,
                                            0xEE6B2800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0xE27F6600,
                                            0xE27F6600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0xD693A400,
                                            0xD693A400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0xCAA7E200,
                                            0xCAA7E200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0xBEBC2000,
                                            0xBEBC2000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0xB2D05E00,
                                            0xB2D05E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x60,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0xA6E49C00,
                                            0xA6E49C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x61,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x9AF8DA00,
                                            0x9AF8DA00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x62,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x8F0D1800,
                                            0x8F0D1800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x63,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x83215600,
                                            0x83215600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x64,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x77359400,
                                            0x77359400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x65,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x6B49D200,
                                            0x6B49D200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x66,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x5F5E1000,
                                            0x5F5E1000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x67,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x53724E00,
                                            0x53724E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x68,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x47868C00,
                                            0x47868C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x69,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x3B9ACA00,
                                            0x3B9ACA00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x6A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x2FAF0800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x6B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x23C34600,
                                            0x23C34600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x6C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x17D78400,
                                            0x17D78400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x6D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            0x0BEBC200,
                                            0x0BEBC200
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x6E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P0",
                                            "ICBID_SLAVE_EBI1",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x6C
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x6C
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x6C
                                }
                            }
                        }
                    }
                })
                Return (GPCC)
            }

            Method (G5MD, 0, NotSerialized)
            {
                Name (GPCC, Package ()
                {
                    Package ()
                    {
                        "DEVICE",
                        "\\_SB.GPU0",
                        Package ()
                        {
                            "COMPONENT",
                            0x05,
                            Package ()
                            {
                                "FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "FSTATE",
                                One
                            },

                            Package ()
                            {
                                "INIT_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "PRELOAD_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "ABANDON_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                Zero,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                One,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x02,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            }
                        }
                    }
                })
                Return (GPCC)
            }

            Method (G6MD, 0, NotSerialized)
            {
                Name (GPCC, Package ()
                {
                    Package ()
                    {
                        "DEVICE",
                        "\\_SB.GPU0",
                        Package ()
                        {
                            "COMPONENT",
                            0x06,
                            Package ()
                            {
                                "FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "FSTATE",
                                One,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "EXIT",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            One
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "FSTATE",
                                0x02,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "PSTATE_SAVE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x06
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x03,
                                            0x6E
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x04
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x04
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "venus_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_xo_clk",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "EXIT",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_xo_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "venus_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            Zero,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x09,
                                            0x12
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x09,
                                            0x12
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x09,
                                            0x12
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x09,
                                            0x14
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x09,
                                            0x14
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x09,
                                            0x14
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_RESTORE"
                                    }
                                }
                            },

                            Package ()
                            {
                                "INIT_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "PRELOAD_FSTATE",
                                0x02
                            },

                            Package ()
                            {
                                "ABANDON_FSTATE",
                                0x02
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                Zero,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            0x0A
                                        }
                                    },

                                    Package ()
                                    {
                                        "DELAY",
                                        Package ()
                                        {
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ahb_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_axi_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_axi_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_axi_clk",
                                            0x0B
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x0B
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    One
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                One,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_xo_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "venus_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x03
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x04
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec1_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x04
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "vcodec0_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "venus_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_video_xo_clk",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    One
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x02,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x1FC4EF40,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x1FC4EF40,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x1FC4EF40,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x11E1A300,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x1A76E700,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x1A76E700,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x1A76E700,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x11E1A300,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x18148D00,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x18148D00,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x18148D00,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x08F0D180,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x13AB6680,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x13AB6680,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x13AB6680,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x08F0D180,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x0BEBC200,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x0BEBC200,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x0BEBC200,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            0x05F5E100,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            0x05F5E100,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            0x05F5E100,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_venus_ctl_core_clk",
                                            0x03,
                                            Zero,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec0_core_clk",
                                            0x03,
                                            Zero,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "video_cc_vcodec1_core_clk",
                                            0x03,
                                            Zero,
                                            0x03
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_VENUS_CFG",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x04
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x04
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x04
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x03,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000051F4D5C00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000513619A00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000050775D800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004FB8A1600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004EF9E5400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004E3B29200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004D7C6D000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004CBDB0E00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x08,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004BFEF4C00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x09,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004B4038A00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004A817C800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000049C2C0600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000490404400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000484548200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000047868C000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000046C7CFE00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x10,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000460913C00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x11,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000454A57A00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x12,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000448B9B800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x13,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000043CCDF600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x14,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000430E23400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x15,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000424F67200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x16,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000004190AB000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x17,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000040D1EEE00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x18,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000401332C00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x19,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003F5476A00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003E95BA800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003DD6FE600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003D1842400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003C5986200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003B9ACA000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003ADC0DE00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x20,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003A1D51C00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x21,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000395E95A00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x22,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000389FD9800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x23,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000037E11D600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x24,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000372261400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x25,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003663A5200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x26,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000035A4E9000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x27,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000034E62CE00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x28,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000342770C00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x29,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000003368B4A00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000032A9F8800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000031EB3C600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000312C80400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000306DC4200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002FAF08000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002EF04BE00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x30,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002E318FC00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x31,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002D72D3A00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x32,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002CB417800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x33,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002BF55B600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x34,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002B369F400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x35,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002A77E3200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x36,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000029B927000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x37,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000028FA6AE00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x38,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000283BAEC00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x39,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000277CF2A00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000026BE36800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000025FF7A600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002540BE400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000248202200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000023C346000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x3F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000230489E00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x40,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000002245CDC00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x41,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000218711A00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x42,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000020C855800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x43,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000200999600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x44,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001F4ADD400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x45,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001E8C21200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x46,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001DCD65000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x47,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001D0EA8E00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x48,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001C4FECC00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x49,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001B9130A00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001AD274800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001A13B8600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001954FC400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000189640200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000017D784000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x4F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001718C7E00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x50,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000165A0BC00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x51,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000159B4FA00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x52,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000014DC93800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x53,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000141DD7600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x54,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0000000135F1B400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x55,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000012A05F200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x56,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000011E1A3000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x57,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x00000001122E6E00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x58,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x000000010642AC00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x59,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0xFA56EA00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0xEE6B2800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0xE27F6600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0xD693A400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0xCAA7E200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0xBEBC2000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x5F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0xB2D05E00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x60,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0xA6E49C00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x61,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x9AF8DA00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x62,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x8F0D1800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x63,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x83215600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x64,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x77359400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x65,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x6B49D200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x66,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x5F5E1000,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x67,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x53724E00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x68,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x47868C00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x69,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x3B9ACA00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x6A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x6B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x23C34600,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x6C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x17D78400,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x6D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            0x0BEBC200,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x6E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_VIDEO_P1",
                                            "ICBID_SLAVE_EBI1",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x6C
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x6C
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x6C
                                }
                            }
                        }
                    }
                })
                Return (GPCC)
            }

            Method (G7MD, 0, NotSerialized)
            {
                Name (GPCC, Package ()
                {
                    Package ()
                    {
                        "DEVICE",
                        "\\_SB.GPU0",
                        Package ()
                        {
                            "COMPONENT",
                            0x07,
                            Package ()
                            {
                                "FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "FSTATE",
                                One,
                                Package ()
                                {
                                    "ENTER",
                                    Package ()
                                    {
                                        "PSTATE_SAVE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x03,
                                            0x0C
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x04,
                                            0x2A
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x04
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "phy_refgen_south",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "NPARESOURCE",
                                        Package ()
                                        {
                                            Zero,
                                            "/arc/client/rail_cx",
                                            0x40
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "EXIT",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            One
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
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "phy_refgen_south",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "NPARESOURCE",
                                        Package ()
                                        {
                                            One,
                                            "/arc/client/rail_cx",
                                            0x40
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_RESTORE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x03,
                                            0x0A
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "INIT_FSTATE",
                                One
                            },

                            Package ()
                            {
                                "PRELOAD_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "ABANDON_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                Zero,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                One,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            One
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
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            0x02
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x02,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_intf_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_intf_clk",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_intf_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_intf_clk",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_intf_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_intf_clk",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_intf_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_intf_clk",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte0_intf_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_pclk1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_esc1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_byte1_intf_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x03,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x19A14780,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x11C31E80,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x18964020,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x11C31E80,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x14810600,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x11E1A300,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x10642AC0,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0BEBC200,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0A37CADB,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x09D5B340,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x08,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x08F0D180,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x09,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x05F5E100,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0A,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x051BD4B0,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0B,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0124F800,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0C,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            Zero,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x04
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x04
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x04
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x04,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000031A4A9F80,
                                            0x000000031A4A9F80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000031A4A9F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x0000000302731B80,
                                            0x0000000302731B80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000302731B80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002EA9B9780,
                                            0x00000002EA9B9780
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002EA9B9780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002D2C41380,
                                            0x00000002D2C41380
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002D2C41380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002BAEC8F80,
                                            0x00000002BAEC8F80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002BAEC8F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002A3150B80,
                                            0x00000002A3150B80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002A3150B80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000028B3D8780,
                                            0x000000028B3D8780
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000028B3D8780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x0000000273660380,
                                            0x0000000273660380
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000273660380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x08,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000025B8E7F80,
                                            0x000000025B8E7F80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000025B8E7F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x09,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000023C346000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000023C346000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000002245CDC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002245CDC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000020C855800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000020C855800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001F4ADD400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001F4ADD400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001DCD65000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001DCD65000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001C4FECC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001C4FECC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001AD274800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001AD274800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x10,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001954FC400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001954FC400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x11,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000017D784000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000017D784000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x12,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x0000000165A0BC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000165A0BC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x13,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000014DC93800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000014DC93800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x14,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x0000000135F1B400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000135F1B400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x15,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000011E1A3000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000011E1A3000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x16,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000010642AC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000010642AC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x17,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0xEE6B2800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xEE6B2800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x18,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0xD693A400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xD693A400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x19,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0xBEBC2000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xBEBC2000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000001F4ADD400,
                                            0xA6E49C00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xA6E49C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000001AD274800,
                                            0x8F0D1800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x8F0D1800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x0000000165A0BC00,
                                            0x77359400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x77359400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x5F5E1000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x5F5E1000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x59682F00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x59682F00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x53724E00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x53724E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x20,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x4D7C6D00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x4D7C6D00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x21,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x47868C00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x47868C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x22,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x4190AB00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x4190AB00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x23,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x3B9ACA00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x3B9ACA00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x24,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x35A4E900
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x35A4E900
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x25,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x2FAF0800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x2FAF0800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x26,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x29B92700
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x29B92700
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x27,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x23C34600
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x23C34600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x28,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x1DCD6500
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x1DCD6500
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x29,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x17D78400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x17D78400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            Zero,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x1C
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x1C
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x1C
                                }
                            }
                        }
                    }
                })
                Return (GPCC)
            }

            Method (G8MD, 0, NotSerialized)
            {
                Name (GPCC, Package ()
                {
                    Package ()
                    {
                        "DEVICE",
                        "\\_SB.GPU0",
                        Package ()
                        {
                            "COMPONENT",
                            0x08,
                            Package ()
                            {
                                "FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "FSTATE",
                                One,
                                Package ()
                                {
                                    "ENTER",

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO1_A",
                                            One,
                                            Zero,
                                            Zero,
                                            Zero,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO24_A",
                                            One,
                                            Zero,
                                            Zero,
                                            Zero,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO26_A",
                                            One,
                                            Zero,
                                            Zero,
                                            Zero,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_dp_pixel_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_dp_link_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_dp_crypto_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_dp_aux_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_dp_link_intf_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_usb3_prim_clkref_en",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_usb_phy_cfg_ahb2phy_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_SAVE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x0C
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x03,
                                            0x2A
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            0x02
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "EXIT",
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            One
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
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_usb_phy_cfg_ahb2phy_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_usb3_prim_clkref_en",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_axi_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_ahb_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_rscc_vsync_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_dp_pixel_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_dp_link_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_dp_crypto_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_dp_aux_clk",
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_dp_link_intf_clk",
                                            One
                                        }
                                    },


                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO26_A",
                                            One,
                                            0x00124F80,
                                            One,
                                            0x07,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO24_A",
                                            One,
                                            0x002EEBB8,
                                            One,
                                            0x07,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "PMICVREGVOTE",
                                        Package ()
                                        {
                                            "PPP_RESOURCE_ID_LDO1_A",
                                            One,
                                            0x000D6D80,
                                            One,
                                            0x07,
                                            Zero,
                                            "HLOS_DRV",
                                            "REQUIRED"
                                        }
                                    },

                                    Package ()
                                    {
                                        "PSTATE_RESTORE"
                                    },

                                    Package ()
                                    {
                                        "PSTATE_ADJUST",
                                        Package ()
                                        {
                                            0x02,
                                            0x0A
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "INIT_FSTATE",
                                One
                            },

                            Package ()
                            {
                                "PRELOAD_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "ABANDON_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                Zero,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    Zero
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    Zero
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                One,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            One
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
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            One
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "FOOTSWITCH",
                                        Package ()
                                        {
                                            "mdss_core_gdsc",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_ahb_clk",
                                            0x02
                                        }
                                    },

                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "gcc_disp_xo_clk",
                                            0x02
                                        }
                                    }
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x02,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x19A14780,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x11C31E80,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x18964020,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x11C31E80,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x14810600,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x11E1A300,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x10642AC0,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0BEBC200,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x08D24D00,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0A37CADB,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x09D5B340,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x08,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x08F0D180,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x09,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x05F5E100,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0A,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x051BD4B0,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0B,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            0x0124F800,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            0x047868C0,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0C,
                                    Package ()
                                    {
                                        "CLOCK",
                                        Package ()
                                        {
                                            "disp_cc_mdss_mdp_clk",
                                            0x03,
                                            Zero,
                                            One
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_APPSS_PROC",
                                            "ICBID_SLAVE_DISPLAY_CFG",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x04
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x04
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x04
                                }
                            },

                            Package ()
                            {
                                "PSTATE_SET",
                                0x03,
                                Package ()
                                {
                                    "PSTATE",
                                    Zero,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000031A4A9F80,
                                            0x000000031A4A9F80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000031A4A9F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    One,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x0000000302731B80,
                                            0x0000000302731B80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000302731B80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x02,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002EA9B9780,
                                            0x00000002EA9B9780
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002EA9B9780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x03,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002D2C41380,
                                            0x00000002D2C41380
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002D2C41380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x04,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002BAEC8F80,
                                            0x00000002BAEC8F80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002BAEC8F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x05,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000002A3150B80,
                                            0x00000002A3150B80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002A3150B80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x06,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000028B3D8780,
                                            0x000000028B3D8780
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000028B3D8780
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x07,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x0000000273660380,
                                            0x0000000273660380
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000273660380
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x08,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000025B8E7F80,
                                            0x000000025B8E7F80
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000025B8E7F80
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x09,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000023C346000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000023C346000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000002245CDC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000002245CDC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000020C855800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000020C855800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001F4ADD400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001F4ADD400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001DCD65000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001DCD65000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001C4FECC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001C4FECC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x0F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001AD274800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001AD274800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x10,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x00000001954FC400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x00000001954FC400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x11,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000017D784000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000017D784000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x12,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x0000000165A0BC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000165A0BC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x13,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000014DC93800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000014DC93800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x14,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x0000000135F1B400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x0000000135F1B400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x15,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000011E1A3000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000011E1A3000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x16,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0x000000010642AC00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x000000010642AC00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x17,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0xEE6B2800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xEE6B2800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x18,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0xD693A400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xD693A400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x19,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000023C346000,
                                            0xBEBC2000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xBEBC2000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000001F4ADD400,
                                            0xA6E49C00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0xA6E49C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1B,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x00000001AD274800,
                                            0x8F0D1800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x8F0D1800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1C,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x0000000165A0BC00,
                                            0x77359400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x77359400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1D,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x5F5E1000
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x5F5E1000
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1E,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x59682F00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x59682F00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x1F,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x53724E00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x53724E00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x20,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x4D7C6D00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x4D7C6D00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x21,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x47868C00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x47868C00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x22,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x4190AB00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x4190AB00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x23,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x3B9ACA00
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x3B9ACA00
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x24,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x35A4E900
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x35A4E900
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x25,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x2FAF0800
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x2FAF0800
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x26,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x29B92700
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x29B92700
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x27,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x23C34600
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x23C34600
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x28,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x1DCD6500
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x1DCD6500
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x29,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            0x000000011E1A3000,
                                            0x17D78400
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            0x2FAF0800,
                                            0x17D78400
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PSTATE",
                                    0x2A,
                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MDP0",
                                            "ICBID_SLAVE_MNOC_HF_MEM_NOC",
                                            Zero,
                                            Zero
                                        }
                                    },

                                    Package ()
                                    {
                                        "BUSARB",
                                        Package ()
                                        {
                                            0x03,
                                            "ICBID_MASTER_MNOC_HF_MEM_NOC",
                                            "ICBID_SLAVE_EBI1",
                                            Zero,
                                            Zero
                                        }
                                    }
                                },

                                Package ()
                                {
                                    "PRELOAD_PSTATE",
                                    0x1C
                                },

                                Package ()
                                {
                                    "PREPARE_PSTATE",
                                    0x1C
                                },

                                Package ()
                                {
                                    "ABANDON_PSTATE",
                                    0x1C
                                }
                            }
                        }
                    }
                })
                Return (GPCC)
            }

            Method (G9MD, 0, NotSerialized)
            {
                Name (GPCC, Package ()
                {
                    Package ()
                    {
                        "DEVICE",
                        "\\_SB.GPU0",
                        Package ()
                        {
                            "COMPONENT",
                            0x09,
                            Package ()
                            {
                                "FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "INIT_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "PRELOAD_FSTATE",
                                Zero
                            },

                            Package ()
                            {
                                "ABANDON_FSTATE",
                                Zero
                            }
                        }
                    }
                })
                Return (GPCC)
            }
