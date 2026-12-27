@echo -off
# rEFInd's "Windows 11" runs the Shell in EFI\S9Once, which runs this
# (startup.nsh beside the Shell). card.sh default <entry> leaves the plain
# refind.conf (S9Diag the default) as refind.base.conf; put it back before
# Windows starts, so the one-shot default lasts for one rEFInd start. If
# U-Boot's marker is lost on Windows' reset and the phone comes back to
# UEFI, rEFInd then runs S9Diag, whose reset finds the marker U-Boot just
# set and brings back Lineage, instead of starting Windows again.
for %a in 0 1 2 3 4 5 6 7 8 9
  if exist fs%a:\s9esp.tag then
    if exist fs%a:\EFI\BOOT\refind.base.conf then
      cp -q fs%a:\EFI\BOOT\refind.base.conf fs%a:\EFI\BOOT\refind.conf
      rm -q fs%a:\EFI\BOOT\refind.base.conf
    endif
    fs%a:\EFI\S9Win\bootmgfw.efi
    reset
  endif
endfor
reset
