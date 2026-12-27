#!/bin/bash
# A real scroll, measured hands-off (docs/ios26-27.md G5, "the scroll measurement"): s9hid's injected swipes, and the display's swap
# ring read with s9frames before and after. Run next to a boot of a GPU entry (xnu-ios27-daily-gpu has fb-bgra=1,
# xnu-ios27-daily-gpu-nobgra hasn't), as experiments/bgra/watch.sh is:
#   experiments/scroll/scroll.sh <run name>            (summary in out/logs/<name>.scroll.txt, shots in out/logs/<name>-scroll-*.png)
# Rounds: the idle home screen (5 s, no touch), Settings' list (ROUNDS sets of 6 swipes up then 6 down, 250 ms each, 700 ms apart),
# and the home screen's pages (4 swipes left, 4 right). s9frames reports each kind of swap event's count and intervals; a frame on the
# panel is "latched" with direct scanout and "copy" without it, and "validated" is what the render server produced.
set -uo pipefail
S=$(cd "$(dirname "$0")/../.." && pwd); NAME=${1:?name}; L=$S/out/logs; OUT=$L/$NAME.scroll.txt; B=/private/var/s9dev/bin
ROUNDS=${ROUNDS:-3}
cd "$S"
sh_() { ./dev-ssh.sh "$@" 2>&1; }
until ./dev-ssh.sh true >/dev/null 2>&1; do sleep 10; done
echo "$(date +%T) dev shell up" | tee "$OUT"; sleep 60
shot() { ./fb-shot.sh "$L/$NAME-scroll-$1.png" 2>&1 | tail -1 | tee -a "$OUT"; }
measure() {   # measure LABEL COMMANDS...: a mark, the commands on the phone, then the events since the mark
  local label=$1; shift
  local m; m=$(sh_ "$B/s9frames mark" | tr -dc 0-9)
  echo "== $label (mark $m)" | tee -a "$OUT"
  sh_ "$*" >/dev/null
  sh_ "$B/s9frames since $m" | tee -a "$OUT"
}
sh_ "$B/s9hid menu" >/dev/null; sleep 8
measure "idle home, 5 s" "sleep 5"
sh_ "$B/s9open com.apple.Preferences" | tail -1 | tee -a "$OUT"; sleep 12; shot settings-top
UP="$B/s9hid swipe 0.5 0.75 0.5 0.25 250; sleep 0.7"
DOWN="$B/s9hid swipe 0.5 0.25 0.5 0.75 250; sleep 0.7"
for r in $(seq 1 "$ROUNDS"); do
  measure "Settings, round $r: 6 swipes up" "$UP; $UP; $UP; $UP; $UP; $UP"
  [ "$r" = 1 ] && shot settings-scrolled
  measure "Settings, round $r: 6 swipes down" "$DOWN; $DOWN; $DOWN; $DOWN; $DOWN; $DOWN"
done
shot settings-end
sh_ "$B/s9hid menu" >/dev/null; sleep 5
LEFT="$B/s9hid swipe 0.8 0.5 0.2 0.5 200; sleep 0.8"
RIGHT="$B/s9hid swipe 0.2 0.5 0.8 0.5 200; sleep 0.8"
measure "home pages: 4 left, 4 right" "$LEFT; $LEFT; $LEFT; $LEFT; $RIGHT; $RIGHT; $RIGHT; $RIGHT"
shot home-end
echo "$(date +%T) done" | tee -a "$OUT"
