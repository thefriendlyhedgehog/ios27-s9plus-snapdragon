# A newer iOS than iPadOS 17.7.11 on the S9+: feasibility review (2026-11-21)

This is a desk review. It didn't use the phone (another session had it) and didn't download any IPSW. Its sources are:
- this repo;
- the upstream UniXNU checkout (`../UniXNU` at `6b24c06`), with its profiles, patches and the community device records in `docs/.vitepress/device-records/`;
- Apple's public firmware list through api.ipsw.me (fetched 2026-11-21);
- the ASoftware READMEs.

Anything about the contents of an IPSW we don't have locally is marked **unverified**.

## The short answer

| Path | Newer than today? | iPhone? | PAC work | Rough effort | Verdict |
|---|---|---|---|---|---|
| **A. iPadOS 18.7.12 (22H390), iPad7,11, arm64** | yes, one major version | no (the pad idiom; a phone identity is experimental) | none | 3–5 weeks | **The best newer target** |
| **B. iOS 16.7.16 (20H392), iPhone X (iPhone10,3), arm64** | no, a downgrade | yes, a real iPhone build | none | 3–6 weeks, plus the GPU risk | **The best iPhone target** |
| C. iOS 18.7.12 (iPhone11,x) or iOS 26/27 (iPhone12,1+), arm64e | yes | yes | a PAC rewriter, plus kernel and kext work | 3–6 months, and it may not finish | research only |

No iPhone build newer than iOS 16 is plain arm64. **A newer iOS *and* an iPhone build means arm64e, which means working around PAC.** If you want the iPhone build, my recommendation is B now and C later as a research track. If you want the newest build, A.

## 1. Candidate builds

### Plain arm64, so no PAC (A11 and older)

Apple's firmware list on 2026-11-21:

| Device | SoC | Newest build | IPSW | Notes |
|---|---|---|---|---|
| iPhone X (iPhone10,3 / 10,6) | A11 | **iOS 16.7.16 (20H392)**, signed | 6.17 GB | The last iPhone that is arm64. Upstream UniXNU lists it as its arm64 iOS target (`docs/guide/requirements.md`). |
| iPhone 8 / 8 Plus (iPhone10,1/2/4/5) | A11 | iOS 16.7.16 (20H392) | 6.16 GB | 16:9 with a Home button: a poor fit for an 18.5:9 panel. |
| iPhone 7 / iPod touch 7 | A10 | iOS 15.8.x | | Older still. Not considered. |
| iPad Pro 2 (iPad7,1–7,4) | A10X | iPadOS 17.7.11 (21H461) | 6.84 GB | Today's target, at the end of its line. |
| iPad 6 (iPad7,5/7,6) | A10 | iPadOS 17.7.11 (21H461) | 6.85 GB | No gain. |
| **iPad 7 (iPad7,11 / 7,12)** | A10 | **iPadOS 18.7.12 (22H390)**, signed 2026-11-09 | 7.89 GB | **The newest arm64 build of any iOS.** iPadOS 26 dropped A10. |

**There is no A10 or A11 build of iOS 17 or 18 for iPhone.** iOS 17 needs A12, which is arm64e.

**Prior art in the community device records** (`../UniXNU/docs/.vitepress/device-records/`):
- **iOS 16.7.16, iPhone X:** profiled for `whyred` (SDM636, ARMv8.0, "the arm64 profile is used"), `nuwa`, `ruby` (reached the touch stage) and `marble` (reached "iOS Hello"). `enchilada` is a OnePlus 6 on **SDM845**, a skeleton record with no evidence yet. Its profile `ios-16.7.16-20H392` is in the fork `dragon120820/UniXNU`, not upstream. `starlte`, the Exynos Galaxy S9, runs iOS 16.5 iPhone X through HakiOS (xnu-8796), with touch and the panel working.
- **iPadOS 18.7.10 (22H374), iPad7,11:** `pong`, `thor`, `zizhan`, `diting` and others, all on SM8475, in the `UniXNU-pong` fork. Their notes say 22H374 "remains arm64". `zizhan` has display, touch, **Adreno 730 rendering** and Wi-Fi.
- `diting` and `thor` present 22H374 with an **iPhone identity**: lockdown answers `iPhone17,1/iPhone/18.7.10`, with "InputUI phone idiom". That's an iPadOS userland reporting itself as a phone. It is unverified how much of SpringBoard follows.

### arm64e (A12 and newer, PAC required)

| Build | Devices | Kernel | What it needs here |
|---|---|---|---|
| iOS 17.x | iPhone XS/XR (iPhone11,x) and newer | xnu-10063 (same as today) | PAC rewrite and fileset kexts. iOS 17 has no long-lived end-of-line build for A12. |
| **iOS 18.7.12 (22H390)** | iPhone11,2/4/6/8 (XS/XS Max/XR), 8.85 GB | xnu-11215 (Darwin 24) | PAC rewrite, an arm64e kernel without PAC hardware, fileset kexts with auth fixups. A12 is ARMv8.3, the nearest baseline to the A75. |
| iOS 26.x / 27.2.1 (24B156) | iPhone12,1 (11) and newer, 10.98 GB | xnu-12377 | Everything above, plus code built for A13+ (v8.4: LRCPC2 `ldapur`, FlagM, LSE2 semantics), which the A75 lacks (**unverified** whether Apple's arm64e baseline really moved). The upstream profiles `ipados-26.5.2-23F84` and `27.0.1-24A446` target this. |

Upstream's arm64e path assumes **real PAC hardware**. The arm64e series adds `native-pac-keys.patch` and `native-pac-arm64-user-jop.patch` (`HAS_NATIVE_PAC`: one shared key set, keys turned on and off around EL0). Every upstream arm64e board is SM8450, SM8550, SM8635 or SM7675, all ARMv9 with FEAT_PAuth. `shennong` (SM8650) on iPhone17,1 27.0.1 is stuck before the MMU comes on. **Nothing upstream runs arm64e on a core without PAC.**

### What an iPhone build changes (B or C)

- **Identity (ADT):**
  - `model` `iPhone10,3`, `target-type` `D22`, `artwork-device-idiom` `phone`, `artwork-device-subtype` 2436, `artwork-scale-factor` 3;
  - `compatible-device-fallback` dropped, `home-button-type = 2`, no `menu` in `button-names` (`UniXNU/docs/guide/mobilegestalt.md`);
  - keep the root `compatible` as the board's own (that page's warning);
  - delete the MobileGestalt cache on #32 at the first boot.
- **MobileGestalt answers that change:**
  - DeviceClass, ProductType, HWModelStr;
  - main-screen width, height, scale and class (CacheExtra);
  - artwork subtype, home-button type and the Face ID and Touch ID capabilities;
  - the telephony keys: `HasBaseband`, `telephony`, `cellular-data`, `sms`, `voip`;
  - the device's colour and enclosure, the sensor housing (the notch) and `DeviceSupportsDisplayZoom`.
- **The panel and its layouts:**
  - iPhone layouts are keyed on screen class (`375w-812h@3x` for the X), and an IPSW's asset catalogues are thinned to its own device's subtype. So use the X's class exactly: 1125 × 2436 at 3x, 375 × 812 points.
  - QSEED3 then scales it 1.215× to **1367 × 2960**, which leaves **36 px of black on each side**. The scaler path is built and worked in `lb1`.
  - A free size such as 1440 × 2960 at 3x (480 × 987 points) gives "Unsupported screen class -1", as `720w-1480h@2x~ipad` did.
  - The X's rounded corners and home-indicator gestures suit this panel. The status bar will leave a gap for a notch the S9+ doesn't have.
- **Telephony and other hardware daemons:**
  - iPhone10,3 is the Qualcomm-modem model. CommCenter, `ptpd`, `wirelessproxd`, `mobileactivationd`'s baseband path and the SIM UI all expect a baseband.
  - Without a baseband node, CommCenter should fall back as on a Wi-Fi iPad or an iPod (**unverified** for iPhone images). Where it loops instead, disable it (`absentd-ios.c` is already the stand-in for missing daemons).
  - Also expect: `pearld`/`biometrickitd` (Face ID, no SEP), the TrueDepth camera, `locationd` (GPS), haptics (`AppleHapticsSupport`), the proximity sensor and the ambient-light sensor.
  - Activation already works passcode-less on the iPad (AppleKeyStoreState). An iPhone also wants an activation record for its IMEI. Don't feed it the S9+'s real IMEI (AGENTS.md).
- **Device tree:**
  - iPad7,1's ADT is a J120 identity on our own `star2qlte.dts`. An iPhone build adds the D22 identity and the buttons.
  - Our own nodes don't change: UFS, display, GPU, touch, USB.
  - D22's own hardware nodes (a baseband `/arm-io/baseband`, cameras, `mic` routing in the audio tables keyed on the board name) must stay **absent**. The comment in the 21H461 profile about `compatible = "J120AP"` (the audio server keys its routing on it) points the same way.

## 2. PAC on the SDM845

**The hardware:** Kryo 385 is Cortex-A75 plus A55, ARMv8.2 with RCpc (LDAPR) and DotProd. It has no FEAT_PAuth, FEAT_JSCVT, FEAT_FCMA, FEAT_LRCPC2 or FEAT_FlagM. The `enchilada` record shows the same CPU features from `/proc/cpuinfo`.

### The hint-space PAC is already a NOP

`PACIASP`/`AUTIASP`, `PACIBSP`/`AUTIBSP`, `PACI[AB]Z`, `AUTI[AB]Z`, `PACI[AB]1716`, `AUTI[AB]1716` and `XPACLRI` are encoded in HINT space. On a core without FEAT_PAuth they execute as NOPs, which is why arm64 slices built with return-address signing run today. BTI landing pads are hints too.

### The rest is UNDEFINED and must be removed

| Instruction | Rewrite (same size) | Hazard |
|---|---|---|
| `RETAA`/`RETAB` | `RET` | Every non-leaf arm64e function ends in `retab`. With trap-and-emulate alone, every return traps, which is far too slow. So the rewrite is required. |
| `BRAA`/`BRAB`/`BRAAZ`/`BRABZ` | `BR Xn` | None. |
| `BLRAA`/`BLRAB`/`BLRAAZ`/`BLRABZ` | `BLR Xn` | None. |
| `ERETAA`/`ERETAB` | `ERET` | Kernel only. |
| `PACIA`/`PACIB`/`PACDA`/`PACDB`/`PACIZA`/…/`PACDZB` | `NOP` | None. Nothing is ever signed. |
| `AUTIA`/…/`AUTDZB` | `NOP` | None. An unsigned pointer "authenticates". |
| `XPACI`/`XPACD` | `NOP` | None. No PAC bits are ever set. |
| `PACGA Xd, Xn, Xm` | a deterministic mix such as `EOR Xd, Xn, Xm` | Callers only compare two results. Nothing in the image is pre-signed with PACGA, unverified. |
| `LDRAA`/`LDRAB Xt, [Xn, #imm]{!}` | `LDR Xt, [Xn, #imm]` | LDRAA takes a signed, scaled offset from −4096 to +4088. `LDR` (unsigned offset) only takes positive offsets, and `LDUR` covers −256..255. A negative offset beyond that, or the pre-index form out of `LDR (pre)`'s ±256, needs a branch to an island. Expected to be rare (mostly offset 0, for the vtable and the isa). |

The rewrite is safe only if it is **total**: if nothing ever signs, nothing ever needs to authenticate. One unrewritten `pac*` in front of a rewritten `aut*` is harmless. One unrewritten `aut*`, `retab` or `ldraa` is a SIGILL. So the rewriter must cover every arm64e executable page.

### Where the rewrite goes

1. **Ahead of time, in the OS image:**
   - Patch every arm64e Mach-O's and every shared subcache's `__TEXT` (and `__TEXT_EXEC`).
   - Recompute the code directories, and so the CDHashes. Regenerate the static and cryptex trust caches with `bundle-ipsw-trust.py`.
   - Rebuild the image. Our root check doesn't hash the image (`native_verified_block_root_authorized` accepts by UUID), so a modified System volume boots.
2. **At page-in, in the kernel** (the neater option). `native-text-fixup.patch` already rewrites signed text in `cs_validate_hash` *after* the page has passed validation. A rule-based pass there ("in an arm64e `__text` page, rewrite every non-hint PAC encoding") covers every binary with no changes to the image or the trust cache. It costs a few µs per 16 KiB page.
   - The risk is a data word in `__text` that happens to match. Darwin keeps jump tables and literals out of `__text`, but check that with a census.
3. **Trap and emulate, as the fallback.** An EL0 undefined-instruction handler in `sleh_synchronous` decodes the PAC family, `FJCVTZS` and `FCMLA`, emulates them, and steps the PC. JIT code needs its own treatment: JavaScriptCore's arm64e assembler emits `pacib`, `blrab`, `retab` and `fjcvtzs` at run time. Turning the JIT off isn't acceptable long-term; see "The JIT" below.

How these compare, with the other approaches ruled out, is in "Emulation or rewriting" below.

### The hard cases

- **Signed data pointers in the shared cache:**
  - Auth slide entries (slide info v3/v5: auth bit, key, diversity) are signed by the kernel's shared-region slider with the process's key (`vm_shared_region_slide_page_v3`, and `ml_default_jop_pid`, which upstream's `native-pac-keys.patch` sets to 1).
  - A kernel built without `ptrauth_calls` writes the plain pointer, which is what we want. So the kernel must be **arm64 (no PAC) but accept arm64e binaries.**
  - For that, patch `grade_binary` and the arm64e subtype checks, take the arm64e thread-state ABI (`__opaque_flags`, with "signed" pc/lr/sp/fp stored plain), and keep the commpage and `hw.optional.arm.FEAT_PAuth` saying no PAC.
- **Vtables and dyld's fixups:** C++ vtables and ObjC/Swift function pointers in images outside the cache are signed by dyld at load time with `pacia`/`pacda`. Those are rewritten to NOPs, so they stay plain and consistent.
- **`FJCVTZS`:** arm64e code built for A12 may use it in compiled C/C++ (`__builtin_arm_jcvt` in JSC's `toInt32`, unverified) and in JSC's JIT. It is one instruction that sets Z. Rewrite it as a branch to a ~20-instruction island, or trap and emulate it.
- **Other v8.3/v8.4 instructions:**
  - `FCMLA`/`FCADD` (Accelerate's complex maths) need a census.
  - For iOS 26 and later, if the baseline is A13: `LDAPUR`/`STLUR` (LRCPC2) can be rewritten as `LDAPR`/`STLR` plus an address add, through an island. FlagM's `CFINV`/`RMIF`/`SETF8/16` need emulation.
  - This is one more reason to prefer iOS 18 (A12 baseline) to 26/27.
- **SME** in newer caches (Accelerate, BNNS, libsystem's memcpy variants for A17 Pro, A18 and M4): it is chosen at run time from `hw.optional.arm.FEAT_SME` and the commpage capability bits. If we report no SME, it's dead code. The risk is code keyed on `cpufamily` instead of feature bits. Report an A12 or A13 cpufamily, not one with SME.
- **The kernel itself:**
  - We build XNU from source, so the kernel can be compiled plain arm64.
  - The prelinked Apple kexts, though, are arm64e. AMFI, APFS, sandbox, IOGPUFamily, IOMobileGraphicsFamily, IOHIDFamily, IOSurface, CoreTrust and corecrypto all use `blraa`/`autda`/`retab`, and on A12+ they ship in a **fileset kernelcache** with `DYLD_CHAINED_PTR_ARM64E_KERNEL` auth fixups.
  - XnuPrelink (`emit_prelink.py` already selects fileset entries for arm64e) would have to emit plain pointers and run the same rewrite over the kexts' text. Kexts aren't paged through `cs_validate_hash`, so this one must be done ahead of time.
  - Our board code that binds Apple vtables (Sdm845Dwc3, GopFramebuffer, the IOAccelerator base) works with "no PAC, names only" today (HANDOFF, USB stage 1), and that holds if every auth is gone.
- **Code that checks PAC on purpose** (an `aut` that is expected to fail, or `ptrauth` self-tests in libobjc/dyld or in `security`/`AMFI` checks of arm64e process attributes): these would pass instead of fail. Generally harmless, but some is security policy in launch constraints (arm64e-only platform binaries). Expect a few surprises.

### Size of the PAC work (C), on top of the base port

| Piece | Estimate |
|---|---|
| A PAC and unsupported-instruction census of one arm64e IPSW (every cache and Mach-O; count every encoding, every `ldraa` offset range, and FJCVTZS/FCMA/LRCPC2/FlagM; and JSC's JIT write mode, per "The JIT") | 2–4 days. **Do this before anything else in C.** |
| The page-in rewriter in `cs_validate_hash`, with islands for `ldraa`/`fjcvtzs` (an island page per image, or emulation) | 1–2 weeks |
| A plain arm64 kernel that runs arm64e userland (subtype grading, thread state, shared-region slider, commpage, sysctl, AMFI and launch-constraint checks) | 2–3 weeks |
| Fileset kernelcache prelink with plain fixups and rewritten kext text, including our USB, display and accelerator ABI re-derived from a fileset | 2–3 weeks |
| Trap-and-emulate fallback, with a counter per instruction type | 1 week |
| The JIT at full speed: the JSC write-path rewriter and its switch fixups (below) | 1–2 weeks per JSC version at first, less once the hook is understood |
| Unknowns found at bring-up (launch constraints, daemons that check arm64e attributes, Swift runtime corners) | weeks; open-ended |

Total: **about 2–4 months** before SpringBoard, assuming the census shows nothing worse. All of the base-port work (section 3) comes on top.

### Emulation or rewriting

Every non-hint PAC instruction raises an undefined-instruction exception on the A75. We can remove those instructions before they run (rewrite), or catch the exception and imitate them (emulate).

Either way, a "signed" pointer stays a plain pointer: signing does nothing and authenticating always passes. Nothing needs real PAC maths (software QARMA) unless something compares against values Apple signed in advance. None has been found; the census should confirm.

| Option | How | For | Against | Verdict |
|---|---|---|---|---|
| **1. Emulate everything** | An EL0 undefined-instruction handler in `sleh_synchronous`: decode, apply the identity, step the PC | ~300 lines in one file; covers every binary and JIT code; the image is untouched | `retab` ends nearly every non-leaf function. At ~1 µs per trap, against tens of millions of returns a second, that is 10–100× slower. | The fallback, never the main path |
| **2. Rewrite the image ahead of time** | A host tool patches the code of every arm64e Mach-O and every shared subcache, recomputes the code directories and trust caches, and rebuilds #30 and #31 | Zero cost at run time. It can use `LC_FUNCTION_STARTS` and `LC_DATA_IN_CODE` to skip data, and it can add islands (out-of-range `ldraa`, `fjcvtzs`). Every change can be checked on the Mac. | Each rule change means a 9 GB image rebuild and a reflash. It must cover the cryptex too. | Required for the kexts, which don't go through the page-in path |
| **3. Rewrite at page-in** | Extend `native-text-fixup.patch`: in `cs_validate_hash`, after a page passes its hash check, rewrite every non-hint PAC encoding in an arm64e text page | No changes to the image or trust cache; every binary is covered, the shared cache included; the rules change with a new kernel, not a new image; a few µs per 16 KiB page, once per page-in | A page can't grow, so there is no room for islands (out-of-range `ldraa` and `fjcvtzs` fall back to option 1). It sees raw pages, so a data word in `__text` that matches would be rewritten (should be rare; the census checks). Pages read through another path would be missed: check `s9-cs-native4k-parallel`. | **The main mechanism for user space** |
| 4. Translate at run time | QEMU-style, or ASoftware's "native EL0 engine" | Handles anything, v8.4 instructions included | A large project, and slow. ASoftware's notes don't say how they handle arm64e; their iOS 26 runs in a virtual machine. | Not worth it |
| 5. Trap at EL2 | | | Qualcomm's hypervisor owns EL2 here, and undefined instructions go to EL1 anyway | Not possible |

**The plan:**
- 3 for the one-to-one cases, which is almost all of user space.
- 1 for the leftovers (out-of-range `ldraa`, `fjcvtzs`, FCMA, FlagM, anything 3 misses), with a counter per instruction type in the log, so a hot spot shows up as a number and can be moved to a rewrite.
- 2 for the kexts, done in XnuPrelink together with writing their fixups as plain pointers.
- The JIT handled as below.

### The JIT

Turning the JIT off isn't viable long-term. On iOS the JIT that matters is WebKit's. Safari and every `WKWebView` app run JavaScript and WebAssembly in a WebContent process, the main process with the dynamic-codesigning entitlement. In-process JavaScriptCore in apps runs without a JIT anyway.

So the problem is narrow: JSC's freshly generated code (`pacib`, `blrab`, `retab`, `fjcvtzs`, and possibly `ldraa`) must be rewritten before it runs. Options 2 and 3 above never see it.

| Option | How | For | Against | Verdict |
|---|---|---|---|---|
| **J1. Rewrite on JSC's write path** | JSC never writes straight into executable memory: new code and later in-place patches go through a few copy routines. Which routine is used depends on the write-protection mode JSC picks at startup: fast permission switching (`pthread_jit_write_protect_np`, which needs Apple's CPU hardware), separate RW/RX mappings with a write thunk (as on older devices), or plain `mprotect`. That choice follows system answers we control (the commpage and sysctls). Steer JSC to the mode with the cleanest single entry point, and redirect it to a small rewriter dylib of ours, admitted by our trust cache and reached through a text fixup. | Full speed. One hook point. Catches later patches (inline caches, jump replacement) as well as new code. | Tied to each JSC version. No room for islands, so out-of-range `ldraa` falls back to emulation. JSC's code buffers should hold only instructions, but that needs checking. | **The main path** |
| **J2. Patch JSC's switches** | Text fixups on runtime capability checks, chiefly "can I use `fjcvtzs`" (`supportsDoubleToInt32ConversionUsingJavaScriptSemantics`), forced to false so the JIT emits its plain conversion | A handful of fixups | The PAC emitters themselves are inlined into hundreds of call sites in a stripped binary, so they can't be patched this way | **Alongside J1** |
| J3. Rewrite JIT pages on first execute | The kernel keeps JIT pages writable or executable, never both. An execute fault rewrites the page and makes it executable and read-only; a write fault makes it writable and non-executable again. This is how binary translators handle self-modifying code. | Generic: any JIT, any JSC version, no JSC knowledge | JSC patches its code constantly, so pages may bounce, at two faults each time. More pmap work in our kernel. | The fallback if J1 is too fragile across iOS versions |
| J4. Emulate in the kernel | Option 1's trap handler | Correct | Every JIT-compiled function return traps | The safety net only |
| J5. Rebuild JSC without PAC | Build the matching WebKit tag for arm64e with pointer signing off, and replace JavaScriptCore in the shared cache | The cleanest result | The largest job: device builds with the public SDK are awkward, the build must keep the SPI the rest of the system uses, and a shared-cache dylib has to be replaced | Only if J1 and J3 both fail |

**The plan:** J1 + J2, with J4 as the net and J3 in reserve.

**Questions for the census:**
- On a CPU with neither Apple's JIT hardware nor PAC, which write mode does the target's JSC choose?
- Where does each mode's copy go?
- Does the JIT emit `ldraa`, and with what offsets?

WebKit's source at the matching tag answers most of this before any IPSW is opened. Also check how WebContent JITs on today's iPadOS 17 port, since the same mode choice applies there already.

## 3. The work tied to 21H461

Found with grep over `unixnu-s9plus/` (excluding `out/`). Each of these would need redoing for any other build:

| File | What is tied to 21H461 |
|---|---|
| `UniXNU-star2qlte/board.toml` | `os_profile`; the `[os_overrides."ipados-17.7.11-21H461"]` prelink roots (with the USB stack); the ADT identity (`artwork-device-subtype` 2224, `vmm-present`, `sleep-disabled`) |
| `UniXNU-star2qlte/porting.toml` | `os_profile` |
| `scripts/build-gop-legacy-display.py`, `package/LegacyDisplayProbe.cpp` | IOMobileFramebufferLegacy's C2/D2/gMetaClass and the field accessor addresses (`0xfffffff0057865cc`…), audited against kernelcache `f18b4df8` |
| `scripts/gen-usb-xdci-21H461.py`, `scripts/usb-xdci-21H461.json`, `package/OriginalUsbXdciABI.h` (generated) | AppleUSBXDCI's vtable (267 slots), size 0x2440, metaclass, ctor/dtor; checks the kernelcache's SHA |
| `package/Sdm845Dwc3.cpp` | field offsets (+0x230/+0x238, +0x2410) and the slot numbers of the T8011 template |
| `package/Sdm845UsbProbe.cpp` | a hard-coded metaclass address `0xfffffff007b29010` |
| `scripts/build-sdm845-ufs-probe.py` | the IOAccelerator base ABI (`ioaccelerator-base-abi.json`, audited in 21H461) and the USB bindings |
| `scripts/seed-hid-reference.py` | seeds ShengHidInput from the 21H461 kernelcache |
| `scripts/make-unixnu-root-image.py`, `make-ramdisk-root.py`, `make-data-ramdisk.py` | the profile path, the IPSW name, `--build 21H461`; the Data volume is the 21H461 `private/var` |
| `package/absentd-ios.c`, `scripts/build-absentd-ios.py`, `scripts/build-devroot-ios.py` | built and signed for iPadOS 17.7.11 (the devroot's owner trust bundle) |
| `build.sh`, `card.sh`, `card/EFI/UniXNU/unixnu.toml` | out paths under `ipados-17.7.11-21H461/`; entry titles |
| `UniXNU-star2qlte/patches/xnu/` (18 `s9-*` patches) | written against xnu-10063: cs-native4k-parallel, exec-log, dyld-trace, trap-log, proc-watch, pmsg-console, mockfs, ufs-probe personality and others. Any other XNU (8796 for iOS 16, 11215 for 18, 12377 for 26/27) means rebasing them. |

**Upstream's profile** (`../UniXNU/profiles/os/ipados-17.7.11-21H461/profile.toml`) pins:
- `kernelcache_sha256`;
- `early_security_init` (AMFI's entry `0xfffffff005ab4ae0`);
- the ABI sets (`IOGPUFamily`, `IOHIDFamily-2031.120.4`, `IOMobileGraphicsFamily`);
- the trust-cache SHAs;
- **`text_fixups`**: byte patches in `dyld_shared_cache_arm64.13` and `.15` and in `BTAudioHALPlugin`, at offsets that hold for this build only.

A new profile must find the equivalents again.

**Outside git:**
- `out/trust/os-root.trustcache`;
- `out/root-image/unixnu-os.img` (6.08 GB) and `unixnu-systemos.img` (3.30 GB);
- the Data seeds;
- #32's Data volume, which has to be reseeded;
- the Metal plugin and Turnip built for iOS 17's `OriginalAcceleratorABI.h`;
- the devroot.

**Partitions:** #30 and #31 were carved to exactly today's image sizes. A different build's images will almost certainly not fit: iPadOS 18's IPSW is 1.05 GB larger, and iPhone X 16.7.16's is 0.7 GB smaller, but its split between the OS image and SystemOS is unknown. So a new target **needs re-carving, which needs your OK** (AGENTS.md), or a scheme that keeps both OSes (taking space from #32 or `userdata`).

**Upstream's arm64e profiles:**
- `ipados-26.5.2-23F84` and `27.0.1-24A446` are iPad17,3 (j820ap, M5) on xnu-12377, with an empty `abi` list and the same prelink roots.
- They come with the `xnu-12377` patch directory (PAC keys, threaded starts, fileset handling, `public-pmap-without-monitor`).
- They help path C with the fileset prelink and 12377's KPIs, but their PAC patches assume hardware keys, which is the opposite of what we need.
- The docs (`docs/guide/requirements.md`) list the arm64 targets as **iOS 16.7.16 (iPhone X)** and **iPadOS 17.7.11**, and say the two "share the arm64 patch series". That is an upstream claim, not something checked here.

## 4. Recommendation

### If "newer" matters most: A, iPadOS 18.7.12 (22H390), iPad7,11

- **Why:**
  - It's the newest build that needs no PAC.
  - It is already running on SM8475 in the `UniXNU-pong` family, with a GPU and Wi-Fi, so a profile, an xnu-11215 patch series and ABI notes exist to borrow (check the licences).
  - The SoC side of our port (UFS, display, touch, Adreno 630, USB, thermals) carries over.
  - Its phone-identity experiment (`diting`) could later give an iPhone-like UI on an 18.x userland.
- **Effort:** 3–5 weeks.
  - Rebasing our 18 patches onto xnu-11215 is the largest piece.
  - Then re-deriving the display, USB, HID and accelerator ABIs from the new kernelcache, rebuilding the images and trust caches, re-carving, reseeding Data, and rebuilding the Metal userland against iOS 18's IOAcceleratorES.
- **Risks:**
  - An iPad 7 is a 10.2" 2160 × 1620 Touch ID iPad, so the pad layouts stay. It brings no wallpaper bundle for our size, as now.
  - The kernelcache format for A10 on iPadOS 18 is unverified (21H461 was legacy-merged, no fileset).
  - Repartitioning.

### If an iPhone build matters most: B, iOS 16.7.16 (20H392), iPhone X

- **Why:** a true iPhone userland (phone layouts, the Phone app, iPhone settings) and no PAC.
  - Several Qualcomm ports target this exact image. The Exynos S9 runs 16.5 for iPhone X.
  - The X's 19.5:9 with rounded corners is the closest Apple class to the S9+'s 18.5:9 panel.
- **Effort:** 3–6 weeks.
  - The xnu-8796 kernel, or upstream's arm64 series if its "shared series" claim holds for a 16.x kernelcache.
  - The phone ADT and MobileGestalt, baseband and Face ID stand-ins, and the 1125 × 2436 surface through QSEED3.
  - Plus the same ABI and image work as A.
- **Risks:**
  - **It's a downgrade** (iOS 16).
  - **The GPU:** our Metal path (AdrenoMetal, metal2vulkan, IOAcceleratorES) is built for iOS 17. No community iOS 16 port claims GPU rendering, so B may fall back to CPU compositing until that's ported.
  - 36 px side bars.
  - Telephony daemons that don't settle.

### C, arm64e with PAC rewriting

Keep this as research. The mechanism would be:
- rewriting at page-in for user space;
- kernel emulation for the leftovers;
- an ahead-of-time rewrite for the kexts;
- a rewriter on JSC's JIT write path, so the JIT stays on at full speed (section 2).

Its first step is cheap and decides everything: the instruction census.

### First concrete steps (none needs the phone)

1. **Decide A or B.** If iPhone wins, take B, and run the C census later.
2. Read the target's `BuildManifest.plist` only, a few hundred KB through a partial-zip read of the IPSW, which is not a full download. That gives the OS and SystemOS image sizes (the re-carve question) and the kernelcache name. Then check its Mach-O header (legacy merged or fileset), the XNU version string and the `AppleUSBXDCI`/`IOMobileFramebufferLegacy` symbols. The kernelcache is ~20–40 MB, so **ask before fetching it.**
3. Get the community profile for the chosen build:
   - for A, `ipados-18.7.10-22H374` from the `UniXNU-pong` family, bumped to 22H390;
   - for B, `ios-16.7.16-20H392` from `dragon120820/UniXNU` or whyred.
   
   Diff it against our 21H461 profile.
4. Plan the partitions with you: re-carve #30 and #31, or keep 21H461 bootable side by side.

The full IPSW (6–8 GB) is needed only after these steps, and only with your go-ahead.
