#!/bin/bash
# Checks that finished children do not stay in the process table as zombies
set -u
SRC="/mnt/c/Users/Роман/source/repos/polytech/network/pr2/src"

"$SRC/build/server_game_multi" > /tmp/zombie_server.log 2>&1 &
SP=$!
sleep 0.7
for i in 1 2 3 4 5; do
    printf 'g\n' | timeout 3 nc -q1 127.0.0.1 1066 > /dev/null
done
sleep 0.6
echo "--- parent pid $SP ---"
ps -o pid,ppid,stat,cmd -p "$SP"
echo "--- children of the parent still in the table ---"
ps -o pid,ppid,stat,cmd --ppid "$SP" || true
echo "--- zombies in the system ---"
ps -eo pid,ppid,stat,cmd | awk '$3 ~ /^Z/ {print}' || true
echo "--- server log ---"
cat /tmp/zombie_server.log
kill "$SP" 2>/dev/null
sleep 0.3
exit 0
