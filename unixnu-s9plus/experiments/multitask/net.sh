# net.sh ROUNDS ADDRESS: internet through the phone's own Wi-Fi. The dev shell's bash can't look names up (no resolv.conf on iOS), so the Mac does:
#   ./dev-ssh.sh "bash -s 6 $(dig +short ipv4.download.thinkbroadband.com | tail -1)" < net.sh Each round fetches 10 MB over plain HTTP from a
# public test file; prints only times and sizes, never the network's name or addresses.
N=${1:-6}; A=${2:?address}; ok=0
for i in $(seq $N); do
  t0=$(date +%s%N)
  n=$( (exec 3<>/dev/tcp/$A/80 && printf 'GET /10MB.zip HTTP/1.1\r\nHost: ipv4.download.thinkbroadband.com\r\nUser-Agent: test/1.0\r\nConnection: close\r\n\r\n' >&3 && cat <&3) 2>/dev/null | wc -c)
  t1=$(date +%s%N); ms=$(( (t1 - t0) / 1000000 ))
  [ "$n" -gt 10000000 ] && ok=$((ok + 1))
  echo "round $i: $n bytes in $ms ms, $(( n * 8 / (ms + 1) / 1000 )) Mbit/s"
done
echo "$ok of $N complete"
