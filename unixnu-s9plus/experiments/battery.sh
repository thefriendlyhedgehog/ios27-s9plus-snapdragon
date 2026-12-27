# The battery (Sdm845Battery.cpp; HANDOFF "Thermals and power", "The battery"). Read-only.
#   SHELL_SCRIPT=experiments/battery.sh USB=1 ENTRY=xnu-dev ./timed-run.sh <name>
# The kernel logs "s9batt:" lines every 10 s into <name>.xnu.txt; this checks iOS's side: that powerd runs and what it keeps.
# No ioreg from this shell (AMFI kills it), so powerd's view comes from <name>.syslog.txt (grep powerd, Battery, PowerSource).
step powerd 'ps axo pid,etime,time,comm | grep -E "powerd|SpringBoard|thermalmonitord|PowerUIAgent|powerlogd" | grep -v grep'
step powerd-files <<'X'
for d in /var/root/Library/Preferences /var/mobile/Library/Preferences /private/var/preferences /var/db; do
  find "$d" -maxdepth 2 \( -iname '*power*' -o -iname '*batt*' \) -printf '%TT %s %p\n' 2>/dev/null
done
X
pause 120
step powerd-later 'ps axo pid,etime,time,comm | grep -E "powerd|SpringBoard" | grep -v grep'
step powerd-prefs 'for f in /var/root/Library/Preferences/com.apple.powerd*.plist /private/var/preferences/com.apple.powerd*.plist; do [ -f "$f" ] && { echo "== $f"; plutil -p "$f" 2>/dev/null | head -n 40; }; done; true'
