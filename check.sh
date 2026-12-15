#!/bin/sh
# SPDX-License-Identifier: MIT
# Runs HELLO and NETEST from DIR in DOSBox-X, headless and silent.
# Fails unless HELLO prints its checksum and NETEST prints PASS.
#
#   ./check.sh [DIR]      DIR: the build directory (default build)
#   CHECK_TIMEOUT=60      seconds before DOSBox-X is killed
set -u
dir=$(cd "${1:-build}" && pwd) || exit 1
for f in HELLO.EXE CKSUM.DLL NETEST.EXE NETESTD.DLL; do
    [ -f "$dir/$f" ] || { echo "check: $dir/$f missing" >&2; exit 1; }
done
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
rm -f "$dir/HELLO.TXT" "$dir/NETEST.TXT"

cat > "$tmp/dosbox.conf" <<EOF
[dosbox]
memsize=16
[cpu]
core=normal
cycles=max
[mixer]
nosound=true
[speaker]
pcspeaker=false
[sblaster]
sbtype=none
[midi]
mpu401=none
[autoexec]
mount c "$dir"
c:
HELLO > HELLO.TXT
NETEST > NETEST.TXT
exit
EOF

SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy \
    timeout "${CHECK_TIMEOUT:-60}" dosbox-x -conf "$tmp/dosbox.conf" \
    -nopromptfolder -fastlaunch -nomenu > "$tmp/dosbox.log" 2>&1
rc=$?
[ $rc -eq 124 ] && echo "check: DOSBox-X timed out" >&2

cat "$dir/HELLO.TXT" "$dir/NETEST.TXT" 2>/dev/null
grep -q '^Fletcher-16 ' "$dir/HELLO.TXT" 2>/dev/null || {
    echo "check: HELLO failed" >&2; exit 1; }
tail -n 1 "$dir/NETEST.TXT" 2>/dev/null | grep -q '^PASS' || {
    echo "check: NETEST failed" >&2; exit 1; }
echo "check: ok"
