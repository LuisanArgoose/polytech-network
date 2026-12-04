#!/bin/bash
# Demonstration of the pr2 lab (L4 sockets). Run inside WSL:
#   bash /mnt/c/Users/Роман/source/repos/polytech/network/pr2/src/tests/demo.sh iterative
#   bash /mnt/c/Users/Роман/source/repos/polytech/network/pr2/src/tests/demo.sh multi
set -u

BASE="/mnt/c/Users/Роман/source/repos/polytech/network/pr2"
SRC="$BASE/src"
RUN="$BASE/runs"
PORT=1066
MODE="${1:-all}"
mkdir -p "$RUN"

say()  { echo; echo "===== $* ====="; }
listen() { ss -tlnp 2>/dev/null | grep ":${PORT}" || echo "LISTEN: socket ${PORT} is not found"; }
established() { ss -tanp 2>/dev/null | grep ":${PORT}" | grep ESTAB || echo "ESTAB: no established connections"; }
after_kill() {
    ss -tln 2>/dev/null | grep ":${PORT}" || echo "LISTEN: socket ${PORT} is gone"
    echo "ESTAB: $(ss -tan state established 2>/dev/null | grep -c ":${PORT}") connection(s)"
    echo "TIME-WAIT: $(ss -tan state time-wait 2>/dev/null | grep -c ":${PORT}") socket(s) (they live up to 60 s)"
}

# ---------------------------------------------------------------- iterative
if [ "$MODE" = "iterative" ] || [ "$MODE" = "all" ]; then

say "1. Iterative server: socket is LISTENing"
"$SRC/build/server_game" > "$RUN/01_iterative_server.log" 2>&1 &
SRV=$!
sleep 0.6
echo "server pid: $SRV"
listen | tee "$RUN/02_listen.log"

say "2. telnet client: a whole game (letters g r e n)"
( for c in g r e n; do sleep 0.3; printf '%s\r\n' "$c"; done; sleep 0.3; printf '\004' ) \
  | timeout 8 telnet localhost $PORT > "$RUN/03_telnet_game.log" 2>&1
cat -v "$RUN/03_telnet_game.log"

say "3. Server is busy: the first client holds the connection, the second one waits"
python3 - "$RUN" <<'PY' &
import socket, sys, time
run = sys.argv[1]
c1 = socket.create_connection(("127.0.0.1", 1066), timeout=5)
c1.recv(1024)                 # the greeting
c1.sendall(b"x\n")            # a wrong letter
time.sleep(0.3)
c1.recv(1024)
open(run + "/04_established.log", "w").write("first client connected, peer " + str(c1.getsockname()) + "\n")
time.sleep(4)                 # keep the connection for 4 seconds
c1.close()
PY
CL1=$!
sleep 1
established | tee -a "$RUN/04_established.log"
python3 - <<'PY'
import socket, time
s = socket.create_connection(("127.0.0.1", 1066), timeout=5)
s.settimeout(2)
print("second client: connected, waiting for the greeting...")
try:
    print("second client got:", s.recv(1024))
except socket.timeout:
    print("second client got nothing within 2 s: the iterative server is busy")
s.close()
PY
kill $CL1 2>/dev/null; wait $CL1 2>/dev/null

say "4. Server log"
cat "$RUN/01_iterative_server.log"

say "5. kill the server and look at the socket again"
kill $SRV 2>/dev/null
sleep 0.5
after_kill | tee "$RUN/05_after_kill.log"
wait $SRV 2>/dev/null
fi

# ---------------------------------------------------------------- concurrent
if [ "$MODE" = "multi" ] || [ "$MODE" = "all" ]; then

say "6. Concurrent server: one process per connection"
"$SRC/build/server_game_multi" > "$RUN/10_multi_server.log" 2>&1 &
MULTI=$!
sleep 0.6
echo "server (parent) pid: $MULTI"
listen | tee "$RUN/11_listen.log"

say "7. Two clients play at the same time"
python3 "$SRC/tests/game_client.py" win  gren           > "$RUN/12_client_win.log"  2>&1 &
P1=$!
python3 "$SRC/tests/game_client.py" lose abcdfhijklmno > "$RUN/13_client_lose.log" 2>&1 &
P2=$!
sleep 0.4
echo "--- children of the server while both clients are connected ---"
COLUMNS=200 ps -o pid,ppid,stat,cmd --ppid "$MULTI" | tee "$RUN/14_children.log"
wait $P1; wait $P2

say "8. Client 'win' (letters g r e n)"
cat "$RUN/12_client_win.log"
say "9. Client 'lose' (12 wrong letters)"
cat "$RUN/13_client_lose.log"

say "10. Server log: one child per connection"
cat "$RUN/10_multi_server.log"

say "11. kill the server and look at the socket again"
kill $MULTI 2>/dev/null
sleep 0.5
after_kill | tee "$RUN/15_after_kill.log"
wait $MULTI 2>/dev/null
fi

exit 0
