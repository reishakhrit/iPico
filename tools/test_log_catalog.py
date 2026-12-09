#!/usr/bin/env python3
"""Test for tools/log_catalog.py (IPICO-165): the expected levels of the firmware log lines.

Runs the catalog on the project tree and checks the table it writes:
  - the TSV header (file, line, call, level, rule, text) is the first line of the file and of stdout;
  - the row count is the number of log call sites in firmware/probe/*.c (276 on master 6e0ad76);
  - every level is 0, 1 or 2, and every rule column is rule, default or dynamic;
  - the lines at level 2 by default-deny (no rule of loglevel.c matches) are exactly the ten listed in
    EXPECTED_DEFAULT below. A change of that set is a change of the classification: update the list on purpose.
The level counts are printed for the report, not asserted (they move with every new log line).

Python 3 standard library only. Run from the project root:  python3 -I tools/test_log_catalog.py
Exit code 0 means all checks passed.
"""

import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
TOOL = os.path.join(HERE, "log_catalog.py")

HEADER = ["file", "line", "call", "level", "rule", "text"]
ROWS_ON_MASTER = 276
EXPECTED_DEFAULT = {
    ("firmware/probe/a2dp.c", "650"),
    ("firmware/probe/bt.c", "718"),
    ("firmware/probe/console.c", "139"),
    ("firmware/probe/console.c", "140"),
    ("firmware/probe/console.c", "449"),
    ("firmware/probe/console.c", "454"),
    ("firmware/probe/console.c", "455"),
    ("firmware/probe/rec.c", "242"),
    ("firmware/probe/rec.c", "247"),
    ("firmware/probe/rec.c", "253"),
}

failures = 0
checks = 0


def check(cond, msg):
    global failures, checks
    checks += 1
    if not cond:
        failures += 1
        print("FAIL: " + msg)


def main():
    with tempfile.TemporaryDirectory(prefix="test_log_catalog-") as tmp:
        tsv = os.path.join(tmp, "catalog.tsv")
        res = subprocess.run([sys.executable, "-I", TOOL, "--tsv", tsv], cwd=ROOT, capture_output=True, text=True)
        check(res.returncode == 0, "log_catalog.py exits 0, got %d: %s" % (res.returncode, res.stderr[-300:]))
        with open(tsv, encoding="utf-8") as f:
            lines = f.read().rstrip("\n").split("\n")

    check(lines[0].split("\t") == HEADER, "TSV header is file, line, call, level, rule, text, got %r" % lines[0])
    stdout_first = res.stdout.split("\n")[0]
    check(stdout_first.split("\t") == HEADER, "stdout starts with the same header")

    rows = [l.split("\t") for l in lines[1:]]
    bad_width = [r for r in rows if len(r) != 6]
    check(not bad_width, "every row has six columns (%d bad)" % len(bad_width))
    check(len(rows) == ROWS_ON_MASTER, "row count is %d (log call sites on master 6e0ad76), got %d"
          % (ROWS_ON_MASTER, len(rows)))

    levels = [r[3] for r in rows]
    check(all(l in ("0", "1", "2") for l in levels), "every level is 0, 1 or 2")
    rules = {r[4] for r in rows}
    check(rules <= {"rule", "default", "dynamic"}, "every rule column is rule, default or dynamic, got %s" % sorted(rules))

    default2 = {(r[0], r[1]) for r in rows if r[4] == "default" and r[3] == "2"}
    check(default2 == EXPECTED_DEFAULT,
          "default-deny rows are the ten listed. Extra: %s. Missing: %s"
          % (sorted(default2 - EXPECTED_DEFAULT), sorted(EXPECTED_DEFAULT - default2)))
    dynamic = [r for r in rows if r[4] == "dynamic"]
    check(len(dynamic) == 5, "five dynamic rows (log_line with a variable text), got %d" % len(dynamic))

    counts = {"0": 0, "1": 0, "2": 0}
    for lvl in levels:
        counts[lvl] = counts.get(lvl, 0) + 1
    print("info: level 0: %d, level 1: %d, level 2: %d (not asserted)" % (counts["0"], counts["1"], counts["2"]))
    print("%d check(s), %d failed" % (checks, failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
