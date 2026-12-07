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
    set ps to player state as string
    if ps is "stopped" then return "stopped"
    set n to "-"
    set a to "-"
    set al to "-"
    set d to 0
    try
        set n to (get name of current track) as text
    end try
    try
        set a to (get artist of current track) as text
    end try
    try
        set al to (get album of current track) as text
    end try
    try
        set d to (get duration of current track)
    end try
    set p to 0
    try
        set p to player position
    end try
    return ps & tab & n & tab & a & tab & al & tab & (d as text) & tab & (p as text)
end tell
'''

ACTIONS = {
    "toggle": "playpause",
    "play": "play",
    "pause": "pause",
    "stop": "pause",
}

CTRL_RE = re.compile(r"MARK CTRL (\w+)")
TRACK_RE = re.compile(r"MARK CTRL track (\d+)")


def osa(script):
    r = subprocess.run(["osascript", "-e", script], capture_output=True, text=True, timeout=5)
    return r.stdout.strip()


TRANSLIT = dict(zip(
    "\u0430\u0431\u0432\u0433\u0434\u0435\u0451\u0436\u0437\u0438\u0439\u043a\u043b\u043c\u043d\u043e\u043f\u0440\u0441\u0442\u0443\u0444\u0445\u0446\u0447\u0448\u0449\u044a\u044b\u044c\u044d\u044e\u044f\u0410\u0411\u0412\u0413\u0414\u0415\u0401\u0416\u0417\u0418\u0419\u041a\u041b\u041c\u041d\u041e\u041f\u0420\u0421\u0422\u0423\u0424\u0425\u0426\u0427\u0428\u0429\u042a\u042b\u042c\u042d\u042e\u042f",
    ["a", "b", "v", "g", "d", "e", "e", "zh", "z", "i", "y", "k", "l", "m", "n", "o", "p", "r", "s", "t",
     "u", "f", "kh", "ts", "ch", "sh", "shch", "", "y", "", "e", "yu", "ya",
     "A", "B", "V", "G", "D", "E", "E", "Zh", "Z", "I", "Y", "K", "L", "M", "N", "O", "P", "R", "S", "T",
     "U", "F", "Kh", "Ts", "Ch", "Sh", "Shch", "", "Y", "", "E", "Yu", "Ya"]))
EXTRA = {"ä": "ae", "ö": "oe", "ü": "ue", "ß": "ss", "Ä": "Ae", "Ö": "Oe", "Ü": "Ue", "é": "e", "è": "e", "à": "a",
         "–": "-", "—": "-", "’": "'", "“": '"', "”": '"', "ª": "a"}


def clean(s, n=60):
    # Pico console accepts printed ASCII: Cyrillic and umlauts — transliterated; anything else — "_"
    if not s:
        return "-"
    out = "".join(TRANSLIT.get(ch) or EXTRA.get(ch) or (ch if 32 <= ord(ch) < 127 else "_") for ch in s)
    return out[:n] or "-"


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
    index = 0  # track number for the car
    last_pos_sync = 0
    send("log level 1")  # the bridge needs the MARK CTRL events (level 1, IPICO-161)
    log = open(logpath, "r", errors="replace")
    log.seek(0, os.SEEK_END)
    print("bridge launched; Ctrl-C exit", flush=True)
    try:
        while True:
            # commands from the car
            chunk = log.read() or ""
            if "==== iPod probe" in chunk or "MARK CTRL ext_on" in chunk:
                last.clear()  # Pico rebooted or the car re-entered the mode — send everything again
            for m in TRACK_RE.finditer(chunk):
                n = int(m.group(1))  # car chose track N (next/prev buttons send N±1)
                if n > index:
                    print(f"car: track {n} → Music: Next track", flush=True)
                    osa('tell application "Music" to next track')
                elif n < index:
                    print(f"car: track {n} → Music: previous track", flush=True)
                    osa('tell application "Music" to previous track')
                osa('tell application "Music" to play')  # track selection = “play selected”
                index = n
                last.clear()  # send the song data under this number (the car is waiting for 27 01)
                time.sleep(0.5)
            for m in CTRL_RE.finditer(chunk):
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
                        if last.get("track"):
                            index += 1  # song changed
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
