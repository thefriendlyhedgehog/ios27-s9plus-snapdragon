# Run on the phone's iOS by timed-run.sh USB=1 (through dev-ssh.sh, as bash -s) once the debug shell answers; its output is
# out/logs/<name>.shell.txt. Point SHELL_SCRIPT= at another file to run something else. Keep it read-only and short.
export PATH=/private/var/s9dev/bin:/private/var/s9dev/sbin:$PATH
echo "== $(date) up: $(sysctl -n kern.boottime 2>/dev/null)"
id
uname -a
echo "== processes: $(ps ax | wc -l)"
ps axo pid,user,comm | grep -E 'launchd$|lockdownd|SpringBoard|backboardd|s9devd|dropbear|absentd' | grep -v grep
echo "== mounts"
mount
df -k / /private/var
# (the pair records are /var/root/Library/Lockdown/pair_records/<HostID>.plist; the sandbox keeps this shell out, and pair-sync.py
# keeps the Mac's side in step: HANDOFF "Pairing")
echo "== lockdownd's Trust prompt"
grep -E 'Asking the user|cancelled|Pair for .* (failed|succeeded)' /var/logs/lockdownd.log | tail -n 4 | sed -E 's/[0-9A-Fa-f-]{20,}/<id>/g'
echo "== crash reports"
ls -lat /var/mobile/Library/Logs/CrashReporter 2>&1 | head -n 15
echo "== s9devd.log"
tail -n 20 /private/var/s9dev/log/s9devd.log
