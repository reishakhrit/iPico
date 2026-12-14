#!/usr/bin/env bash
# Desk bench for IPICO-190 (bench, not automatic): the board is on USB at the Mac, one iPhone (Spotify, Premium) paired,
# one BLE client at a time. Each step is one blelog.py call; its output is saved in logs/ and quoted in the result file.
# The script records what happened; it does not decide pass or fail (the reader does, from the quoted lines).
#
#   bash tools/test_bench_ipico190.sh --dry       # print the steps, do not connect
#   bash tools/test_bench_ipico190.sh             # run the steps (the board and the phone must be ready)
#
# Needs the owner for: a track playing on the iPhone (A, B, C), the iPhone volume lowered (D), and the
# "playing" state before each step (the owner or the lead says when). The script waits for the owner between the
# phases only with the pause below; nothing is sent to the phone except through the Pico console.
set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 2
PY="tools/.venv/bin/python"
BL="tools/blelog.py"
RESULT="logs/2026-12-12-bench-ipico190.txt"
DRY=0
[ "${1:-}" = "--dry" ] && DRY=1

step() {  # step <label> <seconds to read> <console command>
  local label="$1" secs="$2" cmd="$3"
  if [ "$DRY" = 1 ]; then
    echo "DRY  [$label] $PY $BL --once $secs \"$cmd\""
    return 0
  fi
  local out="logs/2026-12-12-bench-ipico190-$label.out"
  echo "== [$label] $cmd" | tee -a "$RESULT"
  "$PY" "$BL" --once "$secs" "$cmd" > "$out" 2>&1
  local rc=$?
  echo "   exit $rc, output: $out" | tee -a "$RESULT"
  grep -E 'CMD|MARK CTRL|MARK BT command|MARK VOL|27 04|ACK|ERROR|error|TRACE radio|} FF 55 0[68] 04 00 (01|27)' "$out" \
    | sed 's/^/   | /' | tee -a "$RESULT"
  return $rc
}

pause() {  # pause <text>: the owner does the action, the script waits for Enter
  if [ "$DRY" = 1 ]; then echo "DRY  [owner] $1"; return 0; fi
  echo "** OWNER: $1 (press Enter)" | tee -a "$RESULT"
  read -r _
}

if [ "$DRY" = 0 ]; then
  echo "IPICO-190 desk bench, started $(date -u +%Y-%m-%dT%H:%M:%SZ)" > "$RESULT"
fi

# Preparation: the log at level 2, then the status line
step prep1 8 "log level 2"
step prep2 8 "status"

# A. Seek codes 05, 06, 07 (fast forward and rewind): ACK 00, then 27 04 at once (notifications on)
pause "start a track on the iPhone and let it play"
step A1 8 "radio 04 00 29 06"
step A2 8 "radio 04 00 29 07"
step A3 8 "radio 04 00 29 05"

# B. Previous: above 3 s into the track two AMS Previous presses; below 3 s one press; first track one press
pause "let the current track play for at least 10 s"
step B1 8 "radio 04 00 29 04"
pause "now start the next track (position below 3 s) and do not wait"
step B2 8 "radio 04 00 29 04"

# C. Next: one AMS Next, the track changes
pause "start a track of more than one track on the list (not the first one)"
step C1 8 "radio 04 00 29 03"

# D. Volume ramp after a reset. Mandatory preconditions, checked before EVERY run (IPICO-190, lead decision):
#   D0.1 music PAUSED (bt cmd 1; the phone shows paused: the owner or the lead confirms it);
#   D0.2 phone volume <= 290 permille (status);
#   D0.3 reboot with rec test hang, reconnect (the watcher does it);
#   D0.4 log level 2 from the first connect;
#   D0.5 radio 00 05 and radio 04 00 26 01 right after the reconnect;
#   D0.6 the radio Toggle (radio 04 00 29 01) 3 s after the ramp START (the first step, "MARK BT command to phone 5"),
#        not after the ramp ends;
#   D0.7 pass = more MARK VOL steps after the toggle and "stop reason=done"; fail = "stop reason=other-command".
# D needs one long BLE session (the toggle must be timed): the watcher below drives it through a named pipe.
pause "D0.1: pause the music on the iPhone (bt cmd 1), confirm it is paused"
if [ "$DRY" = 1 ]; then
  echo "DRY  [D0.2] tools/.venv/bin/python tools/blelog.py --once 4 \"status\"  (volume must be <= 290)"
  echo "DRY  [D0.3-D0.7] one long session: $PY $BL < FIFO, watcher: log level 2, rec test hang, reconnect,"
  echo "DRY              log level 2, radio 00 05, radio 04 00 26 01, radio 04 00 29 01 at ramp start + 3 s"
else
  step D02 4 "status"
  if ! grep -q 'STATUS phone volume=' "logs/2026-12-12-bench-ipico190-D02.out" 2>/dev/null; then
    echo "   (no STATUS line: stop, check the board)" | tee -a "$RESULT"
  fi
  vol=$(grep -o 'STATUS phone volume=[0-9]*' "logs/2026-12-12-bench-ipico190-D02.out" | tail -1 | grep -o '[0-9]*$')
  echo "   phone volume: ${vol:-?} permille (must be <= 290)" | tee -a "$RESULT"
  if [ -z "${vol:-}" ] || [ "$vol" -gt 290 ]; then
    echo "   STOP: precondition D0.2 not met (lower the volume with bt cmd 6, one per connection, then repeat D)" | tee -a "$RESULT"
    exit 1
  fi
  FIFO="$(mktemp -u "${TMPDIR:-/tmp}/bench-d-fifo.XXXXXX")"
  mkfifo "$FIFO"
  (tail -f /dev/null > "$FIFO" &)
  nohup sh -c "$PY $BL < '$FIFO' > logs/2026-12-12-bench-ipico190-D-live.out 2>&1" > /dev/null 2>&1 &
  WATCH="$(mktemp "${TMPDIR:-/tmp}/bench-d-watch.XXXXXX.py")"
  cat > "$WATCH" <<'PYW'
import sys, time
live, fifo, out = sys.argv[1], sys.argv[2], sys.argv[3]
def log(m):
    with open(out, "a") as f: f.write(f"{time.time():.3f} {m}\n")
def send(line):
    with open(fifo, "w") as f: f.write(line + "\n")
    log("SENT " + line)
def lines():
    try:
        with open(live, encoding="utf-8", errors="replace") as f: return f.read().split("\n")
    except FileNotFoundError: return []
def wait_for(pred, timeout):
    t0 = time.time()
    while time.time() - t0 < timeout:
        r = pred(lines())
        if r is not None: return r
        time.sleep(0.1)
    return None
conn = lambda L: [i for i, l in enumerate(L) if l.startswith("connected; the log goes below")]
wait_for(lambda L: conn(L)[0] if conn(L) else None, 90)
time.sleep(2); send("log level 2"); time.sleep(2); send("rec test hang"); log("reset requested")
c2 = wait_for(lambda L: conn(L)[1] if len(conn(L)) >= 2 else None, 120)
log(f"reconnect at line {c2}")
send("log level 2"); send("radio 00 05"); send("radio 04 00 26 01")
mark = wait_for(lambda L: next((i for i, l in enumerate(L) if i > (c2 or 0) and "MARK BT command to phone 5" in l), None), 180)
log(f"ramp start at line {mark}")
time.sleep(3); send("radio 04 00 29 01"); log("toggle sent at ramp start + 3 s")
PYW
  nohup python3 -I "$WATCH" "logs/2026-12-12-bench-ipico190-D-live.out" "$FIFO" "logs/2026-12-12-bench-ipico190-D-watch.log" > /dev/null 2>&1 &
  echo "   D: watcher started; read logs/2026-12-12-bench-ipico190-D-live.out (quote MARK VOL, MARK CTRL toggle, stop reason)" | tee -a "$RESULT"
  echo "   after the run: pkill -f blelog.py; pkill -f 'tail -f /dev/null'" | tee -a "$RESULT"
fi

if [ "$DRY" = 1 ]; then
  echo "DRY  end of the steps (the result file is written by a real run)"
else
  echo "end of the bench steps; quote the MARK VOL lines (ramp start, step, stop reason) from $RESULT" | tee -a "$RESULT"
fi
