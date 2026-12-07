#!/bin/zsh
# Continuous recording of the Pico log without gaps. The supervisor restarts blelog at once on any exit,
# each line gets the real time (hh:mm:ss), breaks and restarts are marked with [REC] lines.
# Pico commands are sent without a new connection:  echo "aacvbr 0" > logs/rec/cmd.fifo
# Start: nohup zsh tools/blelog_rec.sh >/dev/null 2>&1 &     Stop: pkill -f blelog_rec.sh; pkill -f blelog.py
cd "${0:A:h}/.." || exit 1
D=logs/rec
mkdir -p $D
F=$D/rec-$(date +%Y%m%d-%H%M%S)-p$$.log  # the process id keeps two recorders started in the same second apart (IPICO-160)
FIFO=$D/cmd.fifo
[ -p $FIFO ] || mkfifo $FIFO
exec 3<>$FIFO   # keep the command channel open so that blelog does not receive the end of the file

stamp() {
  FIFO_PATH=$FIFO python3 -u -c 'import sys,time,os,threading
fifo=os.environ["FIFO_PATH"]
def send():
    try:
        with open(fifo,"w") as f: f.write("rec\n")  # report on the previous launch: after reconnect it is read in full, not as a cut-off history
    except Exception: pass
for l in sys.stdin:
    sys.stdout.write(time.strftime("%H:%M:%S ")+l); sys.stdout.flush()
    if "log goes below" in l: threading.Timer(4, send).start()'
}

echo "$(date +%H:%M:%S) [REC] recording started $(date '+%F'), file $F" >> $F
while true; do
  echo "$(date +%H:%M:%S) [REC] launch blelog" >> $F
  tools/.venv/bin/python -u tools/blelog.py <&3 2>&1 | stamp >> $F
  echo "$(date +%H:%M:%S) [REC] blelog completed (code ${pipestatus[1]}), restart in 1 s" >> $F
  sleep 1
done
