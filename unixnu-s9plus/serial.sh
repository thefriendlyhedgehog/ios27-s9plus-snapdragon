# Sourced by the scripts that talk to the phone: sets ANDROID_SERIAL, which adb obeys. It comes from the environment, else from
# unixnu-s9plus/serial.local (one line, git-ignored; `adb devices` lists it):
#   echo <your S9+'s serial> > unixnu-s9plus/serial.local
# There is no fallback to "the only device on adb": these scripts write partitions, and another phone may be plugged in. If both are
# set they must agree, so a serial left over in the shell can't send a write to the wrong phone.
_serial_file=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/serial.local
_serial_local=$(head -1 "$_serial_file" 2>/dev/null | tr -d '[:space:]' || true)
if [ -n "${ANDROID_SERIAL:-}" ] && [ -n "$_serial_local" ] && [ "$ANDROID_SERIAL" != "$_serial_local" ]; then
	echo "ANDROID_SERIAL names another device than $_serial_file: unset it, or correct the file" >&2; exit 1
fi
export ANDROID_SERIAL=${ANDROID_SERIAL:-$_serial_local}
[ -n "$ANDROID_SERIAL" ] || { echo "which phone? set ANDROID_SERIAL, or write its serial to $_serial_file (see adb devices)" >&2; exit 1; }
unset _serial_file _serial_local
