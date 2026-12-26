#!/usr/bin/env python3
"""Catalog of the firmware log lines and their levels (IPICO-165). Reads only; changes nothing.

Finds every log call in firmware/*.c and its module directories (log_line("...") and ctx->log("...")), turns the format string into a sample
line (conversions replaced by sample values), and asks the host build of loglevel_of() for the level of each line.
The level rules are read from the source of loglevel.c: a line that matches no rule is level 2 by default (default-deny).

Usage (from the project root):
    python3 tools/log_catalog.py                  # table on stdout, summary at the end
    python3 tools/log_catalog.py --tsv out.tsv    # also write the table as TSV

Samples: each conversion is replaced by 0 (numbers) or x (strings), so a level that depends on a value (for example
"MARK VOL ramp stop reason=..." or "MARK VOL baseline fallback=...") is shown for the sample only; those rows need the
extra rows of the expected table (tests/log_catalog_expected.tsv).
A conditional first argument (cond ? "a" : "b") gives one row per branch; the call site is counted once.

Table columns (TSV, header in the first line): file, line, call, level, rule, text
    rule = "rule"     a rule of loglevel.c matches the text (explicit level)
           "default"  no rule matches: level 2 by default-deny (report these)
           "dynamic"  the format is only a variable text (e.g. log_line("%s", s)): the level depends on the value
Needs a C compiler (cc). The compiled driver is built in a temporary directory, outside the repository.
"""
import argparse
import glob
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROBE = os.path.join(ROOT, "firmware")
SOURCE_DIRS = ("", "a2dp", "bt", "console", "ext", "iap", "pl2303")  # firmware/ and its module directories

CALL_RE = re.compile(r'(?:\blog_line|ctx->log)\s*\(')
CONV_RE = re.compile(r'%[-+ #0]*\d*(?:\.\d+)?(?:hh|h|ll|l|z|j|t)?([diouxXcsfeEgGpn%])')
DRIVER = r'''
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
'''


def unescape(s):
    out = []
    i = 0
    while i < len(s):
        c = s[i]
        if c == "\\" and i + 1 < len(s):
            n = s[i + 1]
            out.append({"n": "\n", "r": "\r", "t": "\t", '"': '"', "\\": "\\", "'": "'"}.get(n, n))
            i += 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


def read_literal(src, i):
    """src[i] is a double quote: returns (text, next index) of the C string literal."""
    j = i + 1
    raw = []
    while j < len(src) and src[j] != '"':
        if src[j] == "\\" and j + 1 < len(src):
            raw.append(src[j : j + 2])
            j += 2
        else:
            raw.append(src[j])
            j += 1
    return unescape("".join(raw)), j + 1


def is_declaration(src, start):
    """True when the match is a definition or a declaration: a type word before the name on the same line."""
    line_start = src.rfind("\n", 0, start) + 1
    return re.search(r"\b(void|int|bool|static|extern)\s*$", src[line_start:start]) is not None


def first_arg_formats(src, i):
    """The format alternatives of a call: the string literals of its first argument, starting at src[i] (after the
    opening parenthesis). Adjacent literals are joined ("a" "b"), also across a macro such as HELP_MAKEUP, which is
    not expanded (its text is not in the sample). Each branch of a conditional first argument (cond ? "a" : "b") is
    returned on its own. A first argument without a literal (a variable) gives an empty list."""
    groups = []
    cur = None
    depth = 0
    while i < len(src):
        ch = src[i]
        if ch in " \t\r\n":
            i += 1
            continue
        if ch == '"':
            text, i = read_literal(src, i)
            cur = (cur or "") + text
            continue
        if ch == "(":
            depth += 1
        elif ch == ")":
            if depth == 0:
                break
            depth -= 1
        elif ch == "," and depth == 0:
            break
        elif ch in "?:" and depth == 0 and cur is not None:
            groups.append(cur)   # the branch of a conditional ends here
            cur = None
        i += 1
    if cur is not None:
        groups.append(cur)
    return [g for g in groups if g]


def calls_in(src):
    """Yields (line number, format text, call name), one per format alternative of each log call of the file."""
    for m in CALL_RE.finditer(src):
        if is_declaration(src, m.start()):
            continue
        line_no = src.count("\n", 0, m.start()) + 1
        call = m.group(0).rstrip("( ")
        for fmt in first_arg_formats(src, m.end()):
            yield line_no, fmt, call


def sites(src):
    """Yields (line number, call name, has a literal format) for each call site of the file, declarations excluded."""
    for m in CALL_RE.finditer(src):
        if is_declaration(src, m.start()):
            continue
        yield (src.count("\n", 0, m.start()) + 1, m.group(0).rstrip("( "),
               bool(first_arg_formats(src, m.end())))


def sample(fmt):
    """The format with every conversion replaced by a sample value; the line ends are removed."""
    def repl(m):
        conv = m.group(1)
        if conv == "%":
            return "%"
        if conv == "s":
            return "x"
        if conv in "feEgG":
            return "0.0"
        return "0"
    s = CONV_RE.sub(repl, fmt)
    return s.replace("\r", "").replace("\n", " ").strip()


def rules_of_loglevel(src):
    """Prefixes that loglevel.c tests with starts(m, "...") and the level that the test returns (the first return)."""
    body = src[src.index("uint8_t loglevel_of("):]
    body = body[: body.index("\n}\n") + 2]
    rules = []
    for m in re.finditer(r'starts\(m,\s*"((?:[^"\\]|\\.)*)"\)', body):
        rules.append(unescape(m.group(1)))
    for m in re.finditer(r'has\(m,\s*"((?:[^"\\]|\\.)*)"\)', body):
        rules.append(unescape(m.group(1)))
    return rules


def build_driver(tmp):
    drv = os.path.join(tmp, "driver.c")
    with open(drv, "w", encoding="utf-8") as f:
        f.write(DRIVER)
    exe = os.path.join(tmp, "driver")
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-I", PROBE, drv, os.path.join(PROBE, "loglevel.c"), "-o", exe],
                   check=True)
    return exe


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tsv", help="also write the table as TSV to this path")
    ap.add_argument("--formats", action="store_true",
                    help="print only the format strings: file, line, call, format (tab-separated), no levels")
    args = ap.parse_args(argv)
    with open(os.path.join(PROBE, "loglevel.c"), encoding="utf-8") as f:
        loglevel_src = f.read()
    rules = rules_of_loglevel(loglevel_src)
    rows = []
    fmt_rows = []
    site_list = []   # (file, line, call, has literal) for every call site (declarations excluded)
    for path in [p for d in SOURCE_DIRS for p in sorted(glob.glob(os.path.join(PROBE, d, "*.c")))]:
        with open(path, encoding="utf-8", errors="replace") as f:
            src = f.read()
        rel = os.path.relpath(path, ROOT)
        for line_no, call, has in sites(src):
            site_list.append((rel, line_no, call, has))
        for line_no, fmt, call in calls_in(src):
            rows.append([rel, line_no, call, sample(fmt)])
            fmt_rows.append([rel, str(line_no), call, fmt.replace("\r", "").replace("\n", " ").strip()])
    if args.formats:
        for r in fmt_rows:
            print("\t".join(r))
        return 0
    with tempfile.TemporaryDirectory(prefix="log_catalog-") as tmp:
        exe = build_driver(tmp)
        text = "\n".join(r[3] for r in rows) + "\n"
        out = subprocess.run([exe], input=text, capture_output=True, text=True, check=True).stdout.split()
    levels = [int(x) for x in out]
    table = []
    for (file, line_no, call, text_), lvl in zip(rows, levels):
        matched = any(text_.startswith(p) for p in rules if p)
        dynamic = not re.sub(r"[\s:=()\[\]/,.x0-9-]", "", text_).replace("x", "")  # only sample values: text comes from a variable
        kind = "rule" if matched else "dynamic" if dynamic else "default"
        table.append([file, str(line_no), call, str(lvl), kind, text_])
    header = ["file", "line", "call", "level", "rule", "text"]
    lines = ["\t".join(header)] + ["\t".join(r) for r in table]
    print("\n".join(lines))
    counts = {0: 0, 1: 0, 2: 0}
    for r in table:
        counts[int(r[3])] += 1
    defaults = [r for r in table if r[4] == "default" and r[3] == "2"]
    dynamic = [r for r in table if r[4] == "dynamic"]
    no_literal = [s for s in site_list if not s[3]]
    print(f"\n# call sites: {len(site_list)} (log_line( and ctx->log( calls, declarations excluded; "
          f"a plain grep for them gives the same count plus the declarations); rows: {len(table)} "
          f"(a conditional format gives one row per branch)", file=sys.stderr)
    print(f"# call sites without a literal format (variable text, not in the table): {len(no_literal)}", file=sys.stderr)
    for s in no_literal:
        print(f"#   {s[0]}:{s[1]}  {s[2]}", file=sys.stderr)
    print(f"# lines: {len(table)}; level 0: {counts[0]}; level 1: {counts[1]}; level 2: {counts[2]}", file=sys.stderr)
    print(f"# level 2 by default-deny (no rule matches): {len(defaults)}; text from a variable (level unknown): {len(dynamic)}",
          file=sys.stderr)
    for r in defaults:
        print(f"#   {r[0]}:{r[1]}  {r[5]}", file=sys.stderr)
    if args.tsv:
        with open(args.tsv, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
