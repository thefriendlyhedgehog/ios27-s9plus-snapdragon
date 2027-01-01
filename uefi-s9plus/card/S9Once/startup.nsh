@echo -off
# rEFInd's "Windows 11" runs the Shell in EFI\S9Once, which runs this
# (startup.nsh beside the Shell). card.sh default <entry> leaves the plain
# refind.conf (nothing starts by itself) as refind.base.conf; put it back
# before Windows starts, so the one-shot default lasts for one rEFInd start,
# and a reset that comes back to UEFI waits at the menu instead of starting
# Windows again.
# A test run's run.token (once.sh) is copied to run.seen first, as S9Log does
# for iOS, so U-Boot returns to Lineage even if Windows' restart loses its marker.
for %a in 0 1 2 3 4 5 6 7 8 9
  if exist fs%a:\s9esp.tag then
    if exist fs%a:\EFI\BOOT\refind.base.conf then
      cp -q fs%a:\EFI\BOOT\refind.base.conf fs%a:\EFI\BOOT\refind.conf
      rm -q fs%a:\EFI\BOOT\refind.base.conf
    endif
    if exist fs%a:\EFI\UniXNU\run.token then
      cp -q fs%a:\EFI\UniXNU\run.token fs%a:\EFI\UniXNU\run.seen
    endif
    fs%a:\EFI\S9Win\bootmgfw.efi
    reset
  endif
endfor
reset
