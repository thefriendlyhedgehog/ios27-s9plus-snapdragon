#!/bin/bash
# Run an experiment on the iOS running on the S9+, over the debug shell (dev-ssh.sh), as soon as the shell answers: several
# questions per boot instead of a reboot per question (HANDOFF "The debug loop over USB", "Experiments").
#
#   SHELL_SCRIPT=experiments/<x>.sh USB=1 ENTRY=xnu-dev ./timed-run.sh <name>    (the usual way: any file under experiments/)
#   ./dev-script.sh experiments/<x>.sh out/logs/<name>                           (by hand, while iOS runs)
#
# An experiment is a bash file sourced here, on the Mac, so it can loop and branch. It calls:
#   step NAME 'commands'      run the commands on the phone with bash (or give them on stdin: step NAME <<'EOF' ... EOF)
#   pull NAME PATH...         copy files or directories from the phone into <name>.pull/NAME/ (text files masked)
#   pause SECONDS             wait on the Mac (to sample something twice)
#   note TEXT                 a line in the record
# step returns the remote exit status, and $STEP_OUT is the file with that step's (masked) output, so later steps can depend on it.
#
# Everything goes into <name>.script.txt: per step, its time after the shell answered, its output (stdout and stderr together),
# its exit status and how long it took, then a summary table. <name>.script.tsv holds the table alone.
#
# Read-only by default, since anything changed on #32 persists: each step's bash shadows the commands that write (rm, mv, cp, dd,
# touch, mkdir, ln, chmod, tee, kill, launchctl, sysctl -w, sed -i, tar other than `c...f -` and `t`, ...), and a step whose
# text redirects output anywhere but /dev/null or another descriptor is refused here before it runs. That guards against
# mistakes, not against a determined script (/bin/rm still works). RW=1 in the environment or the experiment lifts both.
#
# Each step runs under the phone's `timeout` (STEP_TIMEOUT s, default 120; exit 124 when it fires). The experiment stops at
# <name>.stop (timed-run.sh makes it when the phone is back in Lineage) or after WAIT s (default 2400) with no shell.
# Output is masked like the crash reports: long hex strings (the UDID), UUIDs and serial, ECID, chip-ID, IMEI, MAC and Wi-Fi values.
S=$(cd "$(dirname "$0")" && pwd)
EXP=$1
BASE=$2
[ -f "$EXP" ] && [ -n "$BASE" ] || { echo "usage: $0 experiment.sh out/logs/<name>" >&2; exit 2; }
OUT=$BASE.script.txt
TSV=$BASE.script.tsv
PULL=$BASE.pull
P=/private/var/s9dev/bin
STEP_TIMEOUT=${STEP_TIMEOUT:-120}
RW=${RW:-0}
TMP=$(mktemp -d "${TMPDIR:-/tmp}/dev-script.XXXXXX")
trap 'rm -rf "$TMP"' EXIT
rm -rf "$PULL"
: > "$OUT"
printf 'n\tstep\tat_s\tsecs\texit\tlines\n' > "$TSV"

now() { perl -MTime::HiRes=time -e 'printf "%.3f\n", time'; }
since() { perl -e 'printf "%.2f", $ARGV[1] - $ARGV[0]' "$1" "$2"; }
mask() {
	perl -pe 's/[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}/<uuid>/g;
		s/[0-9A-Fa-f]{16,}/<hex>/g;
		s/\b((?:[\w-]*serial[\w-]*|ecid|unique[-_ ]?chip[-_ ]?id|chip[-_ ]?id|udid|imei\w*|mac[-_ ]?address\w*|\w*ssid\w*|wifi\w*|wi-fi\w*)["\x27]?\s*[=:]\s*).+/$1<masked>/ig'
}
say() { echo "$*" >> "$OUT"; }
stopped() { [ -e "$BASE.stop" ]; }

# The phone side of every step: the PATH, then (unless RW=1) the write guard
IFS= read -r -d '' PRELUDE <<'EOF'
export PATH=/private/var/s9dev/bin:/private/var/s9dev/sbin:$PATH
if [ "$S9_RW" != 1 ]; then
	s9_ro() { echo "dev-script: '$*' refused, the step is read-only (RW=1 allows writes)" >&2; return 99; }
	for c in rm rmdir unlink mv cp dd ln link mkdir mkfifo mknod touch chmod chown chgrp chflags truncate tee install shred \
		split csplit updatedb sync launchctl kill killall pkill reboot shutdown halt nvram scp rsync ditto unzip patch; do
		eval "$c() { s9_ro $c; }"
	done
	sed() { local a; for a; do case $a in -i*|--in-place*) s9_ro sed -i; return; esac; done; command sed "$@"; }
	sysctl() { local a; for a; do case $a in -w|*=*) s9_ro sysctl "$@"; return; esac; done; command sysctl "$@"; }
	tar() { case "$1 $2" in c*f\ -|-c*f\ -|t*|-t*) command tar "$@" ;; *) s9_ro tar "$@" ;; esac; }
fi
EOF

# Output redirected to a file, outside quotes and other than /dev/null or a descriptor
writes_files() {
	perl -0777 -ne 's/\x27[^\x27]*\x27//g; s/"(?:\\.|[^"\\])*"//g; s/(^|\s)#[^\n]*/$1/g;
		s/\d*>>?\s*\/dev\/null//g; s/&>>?\s*\/dev\/null//g; s/\d*>&\s*[\d-]//g;
		exit(/>|\btee\b/ ? 0 : 1)'
}

N=0
STEP_OUT=
SHELL_AT=
step() {
	local name=$1 body t0 t1 rc lines
	if [ $# -ge 2 ]; then body=$2; else body=$(cat); fi
	stopped && return 255
	N=$((N + 1))
	STEP_OUT=$TMP/step$N.txt
	t0=$(now)
	say ""
	say "=== [$N] $name (+$(since "$SHELL_AT" "$t0") s)"
	if [ "$RW" != 1 ] && printf '%s\n' "$body" | writes_files; then
		echo "dev-script: refused here, the step writes a file (a > redirection or tee); RW=1 allows writes" > "$STEP_OUT"
		rc=98
	else
		{ printf 'S9_RW=%s\n%s\n' "$RW" "$PRELUDE"; printf '%s\n' "$body"; } |
			"$S/dev-ssh.sh" "$P/timeout -k 5 $STEP_TIMEOUT $P/bash -s" 2>&1 | mask > "$STEP_OUT"
		rc=${PIPESTATUS[1]}
	fi
	t1=$(now)
	cat "$STEP_OUT" >> "$OUT"
	lines=$(wc -l < "$STEP_OUT" | tr -d ' ')
	say "--- [$N] $name: exit $rc in $(since "$t0" "$t1") s, $lines lines"
	printf '%s\t%s\t%s\t%s\t%s\t%s\n' "$N" "$name" "$(since "$SHELL_AT" "$t0")" "$(since "$t0" "$t1")" "$rc" "$lines" >> "$TSV"
	return "$rc"
}

pull() {
	local name=$1 t0 t1 rc files list=
	shift
	stopped && return 255
	N=$((N + 1))
	t0=$(now)
	for p; do p=${p#/}; list="$list '${p//\'/\'\\\'\'}'"; done
	say ""
	say "=== [$N] pull $name:$list (+$(since "$SHELL_AT" "$t0") s)"
	mkdir -p "$TMP/pull" "$PULL/$name"
	"$S/dev-ssh.sh" "cd / && $P/tar cf -$list" > "$TMP/pull.tar" 2> "$TMP/pull.err"
	rc=$?
	rm -rf "$TMP/pull"/*
	tar xf "$TMP/pull.tar" -C "$TMP/pull" 2>> "$TMP/pull.err"
	(cd "$TMP/pull" && find . -type f) | while IFS= read -r f; do
		g=$(printf '%s' "${f#./}" | mask)
		mkdir -p "$PULL/$name/$(dirname "$g")"
		if file -b --mime "$TMP/pull/$f" | grep -q '^text/\|application/json\|application/xml'; then
			mask < "$TMP/pull/$f" > "$PULL/$name/$g"
		else
			cp "$TMP/pull/$f" "$PULL/$name/$g"
		fi
	done
	files=$(find "$PULL/$name" -type f | wc -l | tr -d ' ')
	mask < "$TMP/pull.err" >> "$OUT"
	t1=$(now)
	say "--- [$N] pull $name: exit $rc in $(since "$t0" "$t1") s, $files files ($(du -sk "$PULL/$name" | cut -f1) KiB) in $(basename "$PULL")/$name/"
	printf '%s\t%s\t%s\t%s\t%s\t%s\n' "$N" "pull $name" "$(since "$SHELL_AT" "$t0")" "$(since "$t0" "$t1")" "$rc" "$files" >> "$TSV"
	return "$rc"
}

pause() {
	local end=$(( $(date +%s) + $1 ))
	say ""
	say "... pause $1 s"
	while [ "$(date +%s)" -lt "$end" ] && ! stopped; do sleep 1; done
}

note() { say ""; say "# $*"; }

# Wait for the shell, then run the experiment
T_START=$(now)
WAIT=${WAIT:-2400} "$S/dev-ssh.sh" true 2>/dev/null
if [ $? != 0 ]; then
	say "dev-script: no shell after ${WAIT:-2400} s"
	echo "$(date +%T) dev-script: no shell" >&2
	exit 1
fi
SHELL_AT=$(now)
say "dev-script: $(basename "$EXP") at $(date '+%F %T'), the shell answered after $(since "$T_START" "$SHELL_AT") s; read-only: $([ "$RW" = 1 ] && echo no || echo yes)"
echo "$(date +%T) dev-script: the shell answered, running $(basename "$EXP")"
# shellcheck disable=SC1090
source "$EXP"
say ""
say "=== summary (at_s: seconds after the shell answered)"
column -t -s $'\t' "$TSV" >> "$OUT"
echo "$(date +%T) dev-script: $N steps, $(awk -F'\t' 'NR > 1 && $5 != 0' "$TSV" | wc -l | tr -d ' ') nonzero, in $(basename "$OUT")"
