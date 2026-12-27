#!/bin/bash
# Fetch UniXNU at the commit this port is built on, with its submodules, and apply the port's changes:
#   unixnu-s9plus/unixnu-patches/get-unixnu.sh      makes UniXNU/ next to unixnu-s9plus/
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); top=$(cd "$here/../.." && pwd); D=$top/UniXNU
[ ! -e "$D" ] || { echo "$D exists already" >&2; exit 1; }
git clone "${UNIXNU_URL:-https://github.com/UniXNU/UniXNU.git}" "$D"
# UniXNU's main branch was rewritten after this version, so it is asked for by its ID
git -C "$D" cat-file -e 6b24c06ce487e8c48105b7b4635d0d97f7ec6cdd 2>/dev/null || git -C "$D" fetch -q origin 6b24c06ce487e8c48105b7b4635d0d97f7ec6cdd
git -C "$D" checkout -q -B s9plus-ios27 6b24c06ce487e8c48105b7b4635d0d97f7ec6cdd
git -C "$D" submodule update --init --recursive
commit() { git -C "$1" add -A && git -C "$1" -c user.name=s9plus -c user.email=s9plus@localhost commit -q -m "S9+ port"; }
for s in Adreno740 AdrenoMetal ArmCpu GopFramebuffer; do
	git -C "$D/drivers/$s" checkout -q -B s9plus-ios27
	git -C "$D/drivers/$s" apply --whitespace=nowarn "$here/$s.patch"; commit "$D/drivers/$s"
done
git -C "$D" apply --whitespace=nowarn "$here/UniXNU.patch"; commit "$D"
echo "UniXNU is ready in $D"
