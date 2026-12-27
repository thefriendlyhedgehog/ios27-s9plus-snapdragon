# App Store, opened again and again: one start from nothing, then warm returns. Runs on the phone (sh -s ROUNDS); hangs.sh counts the freezes
# between the start and end times it prints. Needs an unlocked phone.
PATH=/private/var/s9dev/bin:$PATH
echo "start $(date '+%Y-%m-%d %H:%M:%S')"
n=0
while [ $n -lt "${1:-4}" ]; do
  s9open com.apple.AppStore > /dev/null 2>&1; sleep 8
  s9open com.apple.Preferences > /dev/null 2>&1; sleep 4
  n=$((n + 1))
done
echo "end $(date '+%Y-%m-%d %H:%M:%S')"
