# Wi-Fi through iOS's own wifid and Settings (s9wifi=7; Sdm845Wifi.cpp "Stage 7", Sdm845WifiNet.cpp), up to the network list:
#   SHELL_SCRIPT=experiments/wifi-ui.sh USB=1 ENTRY=xnu-ios27-user CLEAN=0 CODE_RANGES=... ./timed-run.sh <name>
# States and counts only: the kernel's "s9wifi: station" and "s9wifi: net" lines in <name>.klog.txt say what was asked and answered. Settings'
# Wi-Fi page lists the networks nearby by name, so its picture is cut to the title and the switch before it's kept
# (out/logs/<name>-wifi-top.png).
P=/private/var/s9dev/bin
step procs 'ps axo pid,etime,comm | grep -E "wifid|configd|SpringBoard|WiFi|wifi" | grep -v grep'
pause 45
step open-settings "$P/s9hid menu; sleep 2; $P/s9open com.apple.Preferences"
pause 15
./fb-shot.sh "$BASE-settings.png" 2>&1 | tail -1
step open-wifi "$P/s9open -u prefs:root=WIFI"
pause 20
T=$(mktemp -d); ./fb-shot.sh "$T/full.png" 2>&1 | tail -1
python3 -I -c 'import sys
from PIL import Image
i=Image.open(sys.argv[1]); i.crop((0,0,i.width,int(i.height*0.24))).save(sys.argv[2])' "$T/full.png" "$BASE-wifi-top.png"
rm -rf "$T"
pause 30
step procs-later 'ps axo pid,etime,comm | grep -E "wifid|configd|SpringBoard|Preferences|WiFi|wifi" | grep -v grep'
