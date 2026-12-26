#!/usr/bin/env bash
# Static analysis of the host-compilable firmware sources (IPICO-168). Report only: changes nothing and always
# exits 0, also when findings are reported (the count is printed at the end). Findings are reported on stdout;
# a finding becomes a Bug in Jira after triage (not fixed here).
#
#   bash tools/static_check.sh            # all checks that are installed
#
# Sources: the same files as the host test suites (tools/run_tests.sh, the TESTS list). Hardware headers are
# replaced by the stubs in firmware/tests/stubs where a suite needs them.
# Checks:
#   gcc -fanalyzer  (GCC 10 or newer; the first one found: gcc-16, gcc-15, gcc-14, gcc-13, gcc-12, gcc-11, gcc-10, gcc)
#   clang --analyze (clang static analyzer, every file)
#   -Wsizeof-array-argument -Wsizeof-pointer-div -Wsizeof-pointer-memaccess (warnings, with -Wall -Wextra)
#   cppcheck        (only if installed; reported as "not installed" otherwise)
set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 1
P=firmware
TMP="$(mktemp -d "${TMPDIR:-/tmp}/static_check.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT

# Suites: name|sources|extra flags (the same list as tools/run_tests.sh)
SUITES=()
while IFS= read -r line; do
  case "$line" in
    *'"test_'*'|'*) SUITES+=("$(printf '%s' "$line" | sed -E 's/^ *"//; s/" *$//')") ;;
  esac
done < <(sed -n '/^TESTS=(/,/^)/p' tools/run_tests.sh)

GCC=""
for g in gcc-16 gcc-15 gcc-14 gcc-13 gcc-12 gcc-11 gcc-10 gcc; do
  if command -v "$g" >/dev/null 2>&1 && "$g" -fanalyzer -x c -c /dev/null -o /dev/null >/dev/null 2>&1; then GCC="$g"; break; fi
done

FILES=()
for s in "${SUITES[@]}"; do
  rest="${s#*|}"
  srcs="${rest%%|*}"
  for f in $srcs; do FILES+=("$P/$f"); done
done
# unique
UNIQ=()
while IFS= read -r f; do UNIQ+=("$f"); done < <(printf '%s\n' "${FILES[@]}" | sort -u)
FILES=("${UNIQ[@]}")

INC=(-I "$P" -I "$P/iap" -I "$P/ext" -I "$P/tests/stubs")
FINDINGS=0

echo "== static check: ${#FILES[@]} source files from ${#SUITES[@]} suites"
echo "== gcc: ${GCC:-not found (no -fanalyzer)}; clang: $(command -v clang || echo not found); cppcheck: $(command -v cppcheck || echo not installed)"

if [ -n "$GCC" ]; then
  echo "== gcc -fanalyzer"
  for f in "${FILES[@]}"; do
    out="$("$GCC" -std=c11 -fanalyzer -Wall -Wextra "${INC[@]}" -c "$f" -o "$TMP/a.o" 2>&1)"
    if printf '%s' "$out" | grep -q 'warning:'; then
      printf '%s\n' "$out" | grep 'warning:' | sed 's/^/  /'
      FINDINGS=$((FINDINGS + $(printf '%s' "$out" | grep -c 'warning:')))
    fi
  done
fi

if command -v clang >/dev/null 2>&1; then
  echo "== clang --analyze"
  for f in "${FILES[@]}"; do
    out="$(clang --analyze -std=c11 "${INC[@]}" "$f" -o "$TMP/analysis.plist" 2>&1)"
    if printf '%s' "$out" | grep -q 'warning:'; then
      printf '%s\n' "$out" | grep 'warning:' | sed 's/^/  /'
      FINDINGS=$((FINDINGS + $(printf '%s' "$out" | grep -c 'warning:')))
    fi
  done
fi

echo "== sizeof warnings (clang and gcc, -Wall -Wextra)"
for f in "${FILES[@]}"; do
  out="$(cc -std=c11 -Wall -Wextra -Wsizeof-array-argument -Wsizeof-pointer-div -Wsizeof-pointer-memaccess \
        "${INC[@]}" -c "$f" -o "$TMP/s.o" 2>&1)"
  if printf '%s' "$out" | grep -q 'sizeof'; then
    printf '%s\n' "$out" | grep 'sizeof' | sed 's/^/  /'
    FINDINGS=$((FINDINGS + 1))
  fi
done

if command -v cppcheck >/dev/null 2>&1; then
  echo "== cppcheck"
  cppcheck --quiet --enable=warning,portability --std=c11 "${INC[@]}" "${FILES[@]}" 2>&1 | sed 's/^/  /'
else
  echo "== cppcheck: not installed (skipped)"
fi

echo "== findings: $FINDINGS (report only; not fixed by this script)"
exit 0
