#!/usr/bin/env python3
"""Bridge “Music on Mac ↔ probe in the car”: the Mac temporarily plays the role of the phone.

- Reads the current track from the Music app once a second (title, artist, album, etc.)
  duration, position, state) and on changes sends console commands `meta …` to Pico.
- Follows the picocom log: on the lines `MARK CTRL next|prev|toggle|play|pause|stop` from the car
  It controls Music through osascript.
- Sound: Music → Mac headphone jack → AUX of the car.

Use (from the terminal tab — access to the port is needed):
  python3 tools/music_bridge.py /dev/cu.usbmodem5ACC0548101 logs/<file picocom>.log
No third-party libraries.
"""
import os
import re
import subprocess
import sys
import time

QUERY = '''
tell application "Music"
    if it is not running then return "off"
    set st to player state as string
    if st is "stopped" then return "stopped"
    set t to current track
    return st & tab & (name of t) & tab & (artist of t) & tab & (album of t) & tab & ¬
        ((duration of t) as string) & tab & ((player position) as string)
end tell
'''

ACTIONS = {
    "next": "next track",
    "prev": "previous track",
    "toggle": "playpause",
    "play": "play",
    "pause": "pause",
    "stop": "pause",
}

CTRL_RE = re.compile(r"MARK CTRL (\w+)")


def osa(script):
    r = subprocess.run(["osascript", "-e", script], capture_output=True, text=True, timeout=5)
    return r.stdout.strip()


def clean(s, n=60):
    # Pico console accepts printed ASCII; the rest is replaced
    s = s.encode("ascii", "replace").decode().replace("?", "_") if s else "-"
    return s[:n] or "-"


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    port, logpath = argv[1], argv[2]
    fd = os.open(port, os.O_WRONLY | os.O_NOCTTY | os.O_NONBLOCK)

    def send(cmd):
        os.write(fd, (cmd + "\r").encode())
        time.sleep(0.05)

    last = {}
    index = 0
    last_pos_sync = 0
    log = open(logpath, "r", errors="replace")
    log.seek(0, os.SEEK_END)
    print("bridge launched; Ctrl-C exit", flush=True)
    try:
        while True:
            # commands from the car
            chunk = log.read()
            for m in CTRL_RE.finditer(chunk or ""):
                act = m.group(1)
                if act in ACTIONS:
                    print(f"car: {act} → Music: {ACTIONS[act]}", flush=True)
                    osa(f'tell application "Music" to {ACTIONS[act]}')
            # Music state
            try:
                out = osa(QUERY)
            except subprocess.TimeoutExpired:
                out = ""
            if out in ("off", "stopped", ""):
                if last.get("state") != "stop":
                    send("meta state stop")
                    last["state"] = "stop"
            else:
                parts = out.split("\t")
                if len(parts) >= 6:
                    st, name, artist, album, dur, pos = parts[:6]
                    name, artist, album = clean(name), clean(artist), clean(album)
                    dur_ms = int(float(dur.replace(",", ".")) * 1000)
                    pos_ms = int(float(pos.replace(",", ".")) * 1000)
                    if (name, artist, album) != last.get("track"):
                        index += 1
                        send(f"meta title {name}")
                        send(f"meta artist {artist}")
                        send(f"meta album {album}")
                        send(f"meta len {dur_ms}")
                        send(f"meta pos {pos_ms}")
                        send(f"meta track {index}")
                        last["track"] = (name, artist, album)
                        print(f"track {index}: {name} — {artist} ({album})", flush=True)
                    state = "play" if st == "playing" else "pause"
                    if last.get("state") != state:
                        send(f"meta state {state}")
                        last["state"] = state
                    if time.time() - last_pos_sync > 10:
                        send(f"meta pos {pos_ms}")
                        last_pos_sync = time.time()
            time.sleep(1)
    except KeyboardInterrupt:
        return 0
    finally:
        os.close(fd)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
