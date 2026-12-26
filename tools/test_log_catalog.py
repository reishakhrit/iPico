#!/usr/bin/env python3
"""Test for tools/log_catalog.py and the expected levels of the firmware log lines (IPICO-165).

Checks, on the project tree:
  - the TSV written by log_catalog.py --tsv: header file, line, call, level, rule, text; 324 rows; levels 0..2;
    the default-deny rows (no rule of loglevel.c matches) are exactly the ten in EXPECTED_DEFAULT;
  - log_catalog.py --formats: 324 rows for 315 call sites, four columns (file, line, call, format);
  - firmware/tests/log_catalog_expected.tsv (the expected table, reviewed by hand):
      * every call site has at least one row, and the format column equals the --formats string of the site;
      * every row with a fixed level gets that level from loglevel_of() on its example text (the rules of
        loglevel.c, compiled here); rows marked dynamic are the log_line("%s") sites whose level depends on the value.
The level counts are printed for the report, not asserted.

Python 3 standard library only. Run from the project root:  python3 -I tools/test_log_catalog.py
Exit code 0 means all checks passed.
"""

import glob
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
TOOL = os.path.join(HERE, "log_catalog.py")
PROBE = os.path.join(ROOT, "firmware")
SOURCE_DIRS = ("", "a2dp", "bt", "console", "ext", "iap", "pl2303")  # as in log_catalog.py
EXPECTED = os.path.join(PROBE, "tests", "log_catalog_expected.tsv")

HEADER = ["file", "line", "call", "level", "rule", "text"]
EXPECTED_HEADER = ["file", "line", "call", "format", "example", "level", "note"]
ROWS_ON_MASTER = 324  # rows: 315 call sites (IPICO-211: the console command bootsel and its line are removed; IPICO-210: the line for a serial frame that is too long to send; IPICO-207 crash log: the LR sample line and the early-record cap line; IPICO-203: the phone found by AMS, pairing only with the passkey, bt forget closes every link; IPICO-191 car order: MARK EXT lines for the ignored back select, the full order queue and the full radio wait; IPICO-196 ANCS: subscription and call lines), nine of them with two branches (a conditional format)
CALL_SITES = 315
EXPECTED_DEFAULT = set()  # IPICO-187: no line is default-deny any more (was ten: rec.c, console.c, a2dp.c, bt.c)
EXPECTED_DYNAMIC = 4  # the five log_line("%s") sites minus audio_out.c:99 (anomaly line, fixed example)

DRIVER = r"""
#include <stdio.h>
#include <string.h>
#include "loglevel.h"
int main(void) {
    char line[1024];
    while (fgets(line, sizeof line, stdin)) {
        size_t n = strlen(line);
        if (n && line[n - 1] == '\n') line[--n] = 0;
        printf("%u\n", (unsigned)loglevel_of(line));
    }
    return 0;
}
"""

failures = 0
checks = 0


def check(cond, msg):
    global failures, checks
    checks += 1
    if not cond:
        failures += 1
        print("FAIL: " + msg)


def run_tool(args):
    return subprocess.run([sys.executable, "-I", TOOL] + args, cwd=ROOT, capture_output=True, text=True)


def read_tsv(text):
    return [l.split("\t") for l in text.split("\n") if l != ""]


def build_levels_driver(tmp):
    src = os.path.join(tmp, "driver.c")
    exe = os.path.join(tmp, "driver")
    with open(src, "w", encoding="utf-8") as f:
        f.write(DRIVER)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-I", PROBE, os.path.join(PROBE, "loglevel.c"), src, "-o", exe],
                   check=True)
    return exe


def count_call_sites():
    import re
    n = 0
    for path in [p for d in SOURCE_DIRS for p in glob.glob(os.path.join(PROBE, d, "*.c"))]:
        with open(path, encoding="utf-8", errors="replace") as f:
            src = f.read()
        for m in re.finditer(r'(?<![A-Za-z_])log_line\s*\(|ctx->log\s*\(', src):
            before = src[max(0, m.start() - 12):m.start()]
            if before.endswith("void ") or before.endswith("int "):
                continue  # declaration
            n += 1
    return n


def summary():
    print("%d check(s), %d failed" % (checks, failures))
    return 1 if failures else 0


def main():
    with tempfile.TemporaryDirectory(prefix="test_log_catalog-") as tmp:
        tsv = os.path.join(tmp, "catalog.tsv")
        res = run_tool(["--tsv", tsv])
        check(res.returncode == 0, "log_catalog.py --tsv exits 0, got %d: %s" % (res.returncode, res.stderr[-300:]))
        with open(tsv, encoding="utf-8") as f:
            rows = read_tsv(f.read())
        fm = run_tool(["--formats"])
        check(fm.returncode == 0, "log_catalog.py --formats exits 0, got %d" % fm.returncode)
        formats = read_tsv(fm.stdout)
        exe = build_levels_driver(tmp)
        return check_all(rows, formats, exe)


def check_all(rows, formats, exe):
    # 1. the level table of the tool
    check(rows[0] == HEADER, "TSV header is file, line, call, level, rule, text, got %r" % rows[0])
    body = rows[1:]
    check(len(body) == ROWS_ON_MASTER, "row count is %d, got %d" % (ROWS_ON_MASTER, len(body)))
    check(all(r[3] in ("0", "1", "2") for r in body), "every level is 0, 1 or 2")
    default2 = {(r[0], r[1]) for r in body if r[4] == "default" and r[3] == "2"}
    check(default2 == EXPECTED_DEFAULT,
          "default-deny rows are none. Extra: %s. Missing: %s"
          % (sorted(default2 - EXPECTED_DEFAULT), sorted(EXPECTED_DEFAULT - default2)))
    check(sum(1 for r in body if r[4] == "dynamic") == 5, "five dynamic rows in the tool's table")

    # 2. the format list
    sites_grep = count_call_sites()
    check(sites_grep == CALL_SITES, "independent count of log_line( and ctx->log( calls is %d, want %d" % (sites_grep, CALL_SITES))
    check(len(formats) == ROWS_ON_MASTER and all(len(f) == 4 for f in formats),
          "--formats gives %d rows of four columns" % len(formats))
    sites = {(f[0], f[1]): f[3] for f in formats}  # the last format of a site; used for the line check
    branches = {(f[0], f[1], f[3]) for f in formats}  # every branch of a conditional format is its own row

    # IPICO-211: the console has no bootsel command; flashing over USB at 1200 baud (pl2303/) stays.
    console = [f[3] for f in formats if f[0].startswith("firmware/console/") and "bootsel" in f[3].lower()]
    check(not console, "no log line of console/ names bootsel, got %s" % console)
    src = ""
    for path in glob.glob(os.path.join(PROBE, "console", "*.c")):
        with open(path, encoding="utf-8") as f:
            src += f.read()
    check('"bootsel"' not in src and "reset_usb_boot" not in src, "console/ has no bootsel command")
    check(any(f[3] == "MARK 1200 baud: reboot to BOOTSEL" for f in formats), "the 1200 baud reboot line of pl2303/ stays")

    # 3. the expected table
    if not os.path.exists(EXPECTED):
        check(False, "expected table is missing: %s" % EXPECTED)
        return summary()
    with open(EXPECTED, encoding="utf-8") as f:
        exp = read_tsv(f.read())
    check(exp[0] == EXPECTED_HEADER, "expected table header is %s, got %r" % ("\t".join(EXPECTED_HEADER), exp[0]))
    erows = exp[1:]
    check(all(len(r) == 7 for r in erows), "every expected row has seven columns")
    if not all(len(r) == 7 for r in erows):
        return summary()
    table_sites = {(r[0], r[1]) for r in erows}
    check(table_sites == set(sites), "the expected table covers the call sites. Not in table: %s; extra: %s"
          % (sorted(set(sites) - table_sites)[:5], sorted(table_sites - set(sites))[:5]))
    bad_fmt = [(r[0], r[1], r[3]) for r in erows if (r[0], r[1], r[3]) not in branches]
    check(not bad_fmt, "every row's format is a --formats string of its site (not found: %s)" % bad_fmt[:5])
    rows_by_branch = {(r[0], r[1], r[3]) for r in erows}
    check(rows_by_branch == branches, "every --formats branch has a row. Missing: %s; extra: %s"
          % (sorted(branches - rows_by_branch)[:5], sorted(rows_by_branch - branches)[:5]))
    check(all(r[5] in ("0", "1", "2", "dynamic") for r in erows), "every expected level is 0, 1, 2 or dynamic")
    dynamic_rows = [r for r in erows if r[5] == "dynamic"]
    check(len(dynamic_rows) == EXPECTED_DYNAMIC, "dynamic rows: %d, want %d" % (len(dynamic_rows), EXPECTED_DYNAMIC))

    fixed = [r for r in erows if r[5] != "dynamic"]
    res = subprocess.run([exe], input="\n".join(r[4] for r in fixed) + "\n", capture_output=True, text=True)
    check(res.returncode == 0, "level driver runs")
    got = res.stdout.split()
    check(len(got) == len(fixed), "one level per example")
    for r, g in zip(fixed, got):
        check(g == r[5], "%s:%s example %r: loglevel_of gives %s, table says %s" % (r[0], r[1], r[4], g, r[5]))

    counts = {"0": 0, "1": 0, "2": 0}
    for r in fixed:
        counts[r[5]] += 1
    print("info: expected table %d rows; fixed level 0: %d, level 1: %d, level 2: %d; dynamic: %d (not asserted)"
          % (len(erows), counts["0"], counts["1"], counts["2"], len(dynamic_rows)))
    return summary()


if __name__ == "__main__":
    sys.exit(main())
