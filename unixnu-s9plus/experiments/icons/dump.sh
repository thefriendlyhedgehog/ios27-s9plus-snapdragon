# icondump (2026-12-18): with entry xnu-ios27-icondump (metal-dump=icon), restart iconservicesagent and open Settings, so its icons
# are generated again while the plugin dumps its command buffers into the unified log ("s9dump ..." lines in <name>.syslog.txt).
#   SHELL_SCRIPT=experiments/icons/dump.sh USB=1 ENTRY=xnu-ios27-icondump CLEAN=0 CODE_RANGES=... ./timed-run.sh <name>
RW=1
pause 60
step restart-agent <<'X'
ps axo pid=,comm= | while read p c; do case $c in *iconservicesagent) echo "killing $p"; kill $p;; esac; done
sleep 5
ps axo pid=,comm= | while read p c; do case $c in *iconservicesagent) echo "now $p";; esac; done
X
step open-settings "$P/s9hid menu; sleep 2; $P/s9open com.apple.Preferences"
pause 45
note "$(./fb-shot.sh "$BASE-settings.png" 2>&1 | tail -1)"
pause 20
