#!/usr/bin/env bash
# Documentation checks (IPICO-189). Read only: changes nothing. One line per finding; exit 1 if there is any finding.
#
#   bash tools/test_check_docs.sh                     # all checks; the name check is skipped without a glossary
#   bash tools/test_check_docs.sh /path/glossary.txt  # also the forbidden names: one per line, kept outside the repository
#
# Checks, for every tracked *.md file (third-party licence texts in firmware/aac/ffmpeg are not ours to change):
#   (a) every relative link target exists (anchors, http(s) and mailto links are not followed);
#   (b) no "rc2" or "RC2" anywhere (the history has no release candidate 2);
#   (c) no document (all tracked *.md) describes flashing over Bluetooth: no line with flash or bootsel together with
#       BLE, Bluetooth, blelog, bt commands or wireless; and no bootsel word in any letter case except BOOTSEL in
#       capitals (the button). A line with "1200 baud" (reboot into BOOTSEL over USB) is not a finding for the bootsel word.
#       The user files (README.md, release/README.md, hardware/README.md, firmware/README.md) also do not mention Android;
#   (d) no personal data patterns: e-mail addresses (the vendor licence contacts below are allowed), MAC-address-like
#       strings, VIN-like strings, "Israel";
#   (e) no prices (currency signs with a number, or currency codes with a number) and, with a glossary, no forbidden names;
#   (f) no placeholders (texts that waited for a release or a future fact) in any tracked *.md, exact phrases, case-sensitive:
#       "(filled at", "filled in at", "will be added", "when version 1.0 is published", "is created at the release",
#       "not published yet", "to be filled", "TBD". TODO and "placeholder" are not checked here.
#   (g) no iPico version number in the permanent user documents README.md (except its "Project history" section),
#       firmware/README.md and release/README.md: "v1.0", "ipico-1.0", "release 1.0", "version 1.0", "tag 1.0",
#       "in 1.0", "1.0-rc1" or a bare 0.0 to 1.9. SDK 2.3.1, toolchain 14.2 and sizes such as 3.5 mm are not findings.
set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 2
GLOSSARY="${1:-}"
if [ -n "$GLOSSARY" ] && [ ! -r "$GLOSSARY" ]; then
  echo "check_docs: glossary not readable: $GLOSSARY" >&2
  exit 2
fi

python3 -I - "$ROOT" "$GLOSSARY" <<'PYEOF'
import os, re, subprocess, sys

root, glossary = sys.argv[1], sys.argv[2]
files = subprocess.run(["git", "ls-files", "*.md"], cwd=root, capture_output=True, text=True).stdout.split()
files = [f for f in files if not f.startswith("firmware/aac/ffmpeg/")]
user_files = ["README.md", "release/README.md", "hardware/README.md", "firmware/README.md"]
# vendor licence contacts (public addresses of the licensors, not personal data)
allowed_emails = {"contact@bluekitchen-gmbh.com", "contact@georgerobotics.com.au"}

findings = []
def report(path, num, check, text):
    findings.append("%s:%s  [%s] %s" % (path, num, check, text.strip()[:160]))

LINK = re.compile(r"\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)")
FLASH_BT = re.compile(r"bootsel|flash", re.I)
BLE_CTX = re.compile(r"(\bBLE\b|Bluetooth|blelog|\bbt (?:cmd|status|autoplay|forget)\b|wireless)", re.I)
ANDROID = re.compile(r"android", re.I)
BOOTSEL = re.compile(r"bootsel", re.I)
PLACEHOLDERS = ["(filled at", "filled in at", "will be added", "when version 1.0 is published",
                "is created at the release", "not published yet", "to be filled", "TBD"]
EMAIL = re.compile(r"[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}")
MAC = re.compile(r"\b(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}\b")
VIN = re.compile(r"\b(?=[A-HJ-NPR-Z0-9]{17}\b)(?=[A-Z0-9]*[A-Z])(?=[A-Z0-9]*[0-9])[A-HJ-NPR-Z0-9]{17}\b")
ISRAEL = re.compile(r"isra[eé]l", re.I)
RC2 = re.compile(r"rc2", re.I)
PRICE = re.compile(r"[€£₪¥]\s?\d|\$\s?\d|\b\d+(?:[.,]\d+)?\s?(?:USD|EUR|GBP|ILS|NIS|rub|usd|eur)\b", re.I)
forbidden = []
if glossary:
    with open(glossary, encoding="utf-8") as g:
        forbidden = [w.strip() for w in g if w.strip() and not w.startswith("#")]

for path in files:
    full = os.path.join(root, path)
    with open(full, encoding="utf-8", errors="replace") as f:
        lines = f.read().split("\n")
    base = os.path.dirname(full)
    for n, line in enumerate(lines, 1):
        for m in LINK.finditer(line):
            target = m.group(1)
            if re.match(r"^(https?:|mailto:|#)", target):
                continue
            p = target.split("#")[0]
            if p and not os.path.exists(os.path.normpath(os.path.join(base, p))):
                report(path, n, "a link", "missing target: " + target)
        if RC2.search(line):
            report(path, n, "b rc2", line)
        if FLASH_BT.search(line) and BLE_CTX.search(line):
            report(path, n, "c flash over BT", line)
        if "1200 baud" not in line:
            for m in BOOTSEL.finditer(line):
                if m.group(0) != "BOOTSEL":
                    report(path, n, "c bootsel command", line)
                    break
        for p in PLACEHOLDERS:
            if p in line:
                report(path, n, "f placeholder", line)
                break
        if path in user_files and ANDROID.search(line):
            report(path, n, "c android", line)
        for e in EMAIL.findall(line):
            if e not in allowed_emails:
                report(path, n, "d e-mail", line)
        if MAC.search(line): report(path, n, "d MAC-like", line)
        if VIN.search(line): report(path, n, "d VIN-like", line)
        if ISRAEL.search(line): report(path, n, "d Israel", line)
        if PRICE.search(line): report(path, n, "e price", line)
        for w in forbidden:
            if re.search(re.escape(w), line, re.I):
                report(path, n, "e name", line)

# (g) version numbers in the permanent user documents; the "Project history" section of README.md is exempt
UNIT = r"(?!\.?\d)(?!\s?(?:%|(?:kHz|MHz|kbit|mm|cm|m|ms|s|sec|seconds|V|mA|(?-i:A)|dB|MB|kB)\b))"
VERSION = re.compile(r"\bv\d+\.\d+(?!\.?\d)|\bipico[-_ ]?\d+\.\d+(?!\.?\d)"
                     r"|\b(?:release|(?<!toolchain )version|build|tag)\s+\d+\.\d+(?!\.?\d)"
                     r"|\b(?:in|from)\s+\d+\.\d+" + UNIT +
                     r"|\b\d+\.\d+-rc\d+|(?<!USB )(?<![\d.])[01]\.\d" + UNIT, re.I)
for path in ["README.md", "firmware/README.md", "release/README.md"]:
    full = os.path.join(root, path)
    if not os.path.exists(full):
        continue
    with open(full, encoding="utf-8", errors="replace") as f:
        lines = f.read().split("\n")
    in_history = False
    for n, line in enumerate(lines, 1):
        if path == "README.md" and line.startswith("## "):
            in_history = line.strip() == "## Project history"
        if in_history:
            continue
        if VERSION.search(line):
            report(path, n, "g version number", line)

for path in user_files:
    if not os.path.exists(os.path.join(root, path)):
        print("note: user file not in the tree: " + path)
for f in findings:
    print(f)
print("check_docs: %d files, %d findings" % (len(files), len(findings)))
sys.exit(1 if findings else 0)
PYEOF
