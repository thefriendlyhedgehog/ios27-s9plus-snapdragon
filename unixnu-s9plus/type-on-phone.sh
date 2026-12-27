#!/bin/bash
# Types a line from the Mac's keyboard into whatever text field is focused on the phone's iOS (over USB, through dev-ssh.sh and s9hid), for
# when the touchscreen misses fingers. Meant for passwords: what you type isn't shown, printed, logged or saved, here or on the phone.
#
#   unixnu-s9plus/type-on-phone.sh            asks for the line, types it, then asks whether to press return (Join)
#   unixnu-s9plus/type-on-phone.sh --show     the same, showing what you type
#
# The iOS keyboard must be the US layout.
S=$(cd "$(dirname "$0")" && pwd)
[ "${1:-}" = --show ] && H= || H=-s
[ -t 0 ] || { echo "run it in a terminal, so that you do the typing" >&2; exit 2; }
"$S/dev-ssh.sh" true || { echo "the phone's iOS doesn't answer over USB" >&2; exit 1; }
IFS= read -r $H -p "Text for the phone (tap its text field first): " LINE; echo
[ -n "$LINE" ] || { echo "nothing typed"; exit 1; }
# USB keyboard usages of the US layout, "s" for shift
codes() {
	local lower='abcdefghijklmnopqrstuvwxyz1234567890' plain=' -=[]\;'"'"'`,./' plainu=(2c 2d 2e 2f 30 31 33 34 35 36 37 38)
	local shifted='!@#$%^&*()_+{}|:"~<>?' shiftedu=(1e 1f 20 21 22 23 24 25 26 27 2d 2e 2f 30 31 33 34 35 36 37 38)
	local upper='ABCDEFGHIJKLMNOPQRSTUVWXYZ' i c p
	for ((i = 0; i < ${#LINE}; i++)); do
		c=${LINE:i:1}
		p=${lower%%"$c"*}; [ "$p" != "$lower" ] && { printf '%02x -\n' $((4 + ${#p})); continue; }
		p=${upper%%"$c"*}; [ "$p" != "$upper" ] && { printf '%02x s\n' $((4 + ${#p})); continue; }
		p=${plain%%"$c"*}; [ "$p" != "$plain" ] && { echo "${plainu[${#p}]} -"; continue; }
		p=${shifted%%"$c"*}; [ "$p" != "$shifted" ] && { echo "${shiftedu[${#p}]} s"; continue; }
		return 1
	done
}
OUT=$(codes) || { unset LINE OUT; echo "a character isn't on the US keyboard; nothing was typed" >&2; exit 1; }
unset LINE
# The codes go through ssh's stdin, not a command line
printf '%s\n' "$OUT" | "$S/dev-ssh.sh" 'K=/private/var/s9dev/bin/s9hid; while read u s; do
	if [ "$s" = s ]; then $K -d 400 key 7 0xe1 >/dev/null & sleep 0.15; $K key 7 0x$u >/dev/null; wait; else $K key 7 0x$u >/dev/null; fi; done'
R=$?; unset OUT
[ $R = 0 ] || { echo "the phone stopped answering" >&2; exit 1; }
IFS= read -r -p "Typed. Press return on the phone (Join)? [Y/n] " A
[[ "$A" =~ ^[Nn] ]] || "$S/dev-ssh.sh" '/private/var/s9dev/bin/s9hid key 7 0x28 >/dev/null'
