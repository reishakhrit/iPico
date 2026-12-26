#!/usr/bin/env bash
# Line coverage of the host tests (IPICO-169). Builds every suite of tools/run_tests.sh with --coverage in a temporary
# directory outside the repository, runs it, and merges the gcov line counts of all suites per source file.
# A line counts as covered when any suite executes it. Changes nothing in the repository.
#
#   bash tools/coverage.sh            # table per firmware source file and the total
#
# Needs a GCC with gcov (gcc-16 ... gcc-10 or gcc, with its gcov of the same version).
set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 1
P=firmware
TMP="$(mktemp -d "${TMPDIR:-/tmp}/coverage.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT

GCC=""
for g in gcc-16 gcc-15 gcc-14 gcc-13 gcc-12 gcc-11 gcc-10 gcc; do
  if command -v "$g" >/dev/null 2>&1 && "$g" --coverage -x c -c /dev/null -o "$TMP/probe.o" >/dev/null 2>&1; then
    GCC="$g"
    break
  fi
done
if [ -z "$GCC" ]; then
  echo "coverage: no GCC with --coverage found (gcc-16 ... gcc-10 or gcc)"
  exit 1
fi
GCOV="${GCC/gcc/gcov}"
command -v "$GCOV" >/dev/null 2>&1 || GCOV=gcov

SUITES=()
while IFS= read -r line; do
  case "$line" in
    *'"test_'*'|'*) SUITES+=("$(printf '%s' "$line" | sed -E 's/^ *"//; s/" *$//')") ;;
  esac
done < <(sed -n '/^TESTS=(/,/^)/p' tools/run_tests.sh)

SUMMARY="$TMP/merged.txt"
: > "$SUMMARY"
ran=0
for s in "${SUITES[@]}"; do
  name="${s%%|*}"
  rest="${s#*|}"
  srcs="${rest%%|*}"
  extra=""
  [[ "$rest" == *\|* ]] && extra="${rest#*|}"
  extra="${extra//\$P/$ROOT/$P}"  # the stubs path of the TESTS line, absolute for the suite directory
  dir="$TMP/$name"
  mkdir -p "$dir"
  files=()
  for f in $srcs; do files+=("$ROOT/$P/$f"); done
  # one object per source, so that gcov finds <source>.gcda next to it; then link the suite
  # shellcheck disable=SC2086
  objs=()
  for f in "${files[@]}" "$ROOT/$P/tests/$name.c"; do
    b="$(basename "$f" .c)"
    if ! (cd "$dir" && "$GCC" --coverage -std=c11 -Wall -Wextra -I "$ROOT/$P" -I "$ROOT/$P/iap" -I "$ROOT/$P/ext" $extra -c "$f" -o "$dir/$b.o" > "$dir/build.log" 2>&1); then
      echo "coverage: $name does not compile $b (see the build log in the suite directory)"; exit 1
    fi
    objs+=("$dir/$b.o")
  done
  if ! (cd "$dir" && "$GCC" --coverage "${objs[@]}" -o "$dir/$name" >> "$dir/build.log" 2>&1); then
    echo "coverage: $name does not link"; exit 1
  fi
  if ! (cd "$dir" && "./$name" > "$dir/run.log" 2>&1); then
    echo "coverage: $name FAILED: the coverage numbers would be wrong; fix the test first"; exit 1
  fi
  ran=$((ran + 1))
  for f in $srcs; do
    base="$(basename "$f" .c)"
    [ -f "$dir/$base.gcda" ] || continue
    (cd "$dir" && "$GCOV" -t "$base.gcda" 2>/dev/null) | awk -v src="$P/$f" -v suite="$name" '
      /^ *-:/ { next }                       # not executable
      /^ *#####:/ { n = split($0, a, ":"); printf "%s\t%s\t%d\t0\n", src, a[2] + 0, 0; next }
      { n = split($0, a, ":"); c = a[1]; gsub(/ /, "", c); if (c ~ /^[0-9]+$/) printf "%s\t%s\t%d\t1\n", src, a[2] + 0, c }
    ' >> "$SUMMARY"
  done
done

python3 -I - "$SUMMARY" "$ran" "${#SUITES[@]}" <<'EOF'
import sys, collections
path, ran, total_suites = sys.argv[1], sys.argv[2], sys.argv[3]
hit = collections.defaultdict(set)   # file -> executed lines
exe = collections.defaultdict(set)   # file -> executable lines
with open(path, encoding="utf-8") as f:
    for row in f:
        parts = row.rstrip("\n").split("\t")
        if len(parts) != 4:
            continue
        src, line_no, count, ran_flag = parts[0], int(parts[1]), int(parts[2]), parts[3]
        exe[src].add(line_no)
        if ran_flag == "1" and count > 0:
            hit[src].add(line_no)
print(f"coverage of the host tests: {ran} of {total_suites} suites ran; lines counted in the firmware sources")
print(f"{'file':44s} {'covered':>8s} {'lines':>7s} {'%':>6s}")
tot_c = tot_l = 0
for src in sorted(exe):
    c, n = len(hit[src]), len(exe[src])
    tot_c += c
    tot_l += n
    pct = 100.0 * c / n if n else 0.0
    print(f"{src:44s} {c:8d} {n:7d} {pct:6.1f}")
pct = 100.0 * tot_c / tot_l if tot_l else 0.0
print(f"{'TOTAL':44s} {tot_c:8d} {tot_l:7d} {pct:6.1f}")
EOF
