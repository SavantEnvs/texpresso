#!/usr/bin/env bash
#
# mayhem/test.sh — RUN this repo's OWN functional test suite (already built by mayhem/build.sh).
# exit 0 = pass. EDIT per repo. PATCH-grade oracle: after an agent patches the source, the grader
# rebuilds (build.sh) then runs this. DELETE this file if the repo has no meaningful tests.
#
# IMPORTANT:
#  * Must assert BEHAVIOR/OUTPUT, not just exit status. The oracle has to check asserted values /
#    golden-output diffs / known-answer results — so a PATCH that "fixes" a bug by making the program
#    exit(0) (or any no-op) FAILS here. Running inputs and checking only "exit 0 / didn't crash" is
#    NOT a functional test (it's trivially reward-hackable) — use the project's real assertion suite.
#  * Do NOT build here — mayhem/build.sh already compiled the test suite (with the project's normal
#    flags). This script only RUNS the pre-built tests and reports counts. If the test runner is
#    missing, that's a build.sh bug — fail loudly rather than silently rebuilding.
#  * REQUIRED OUTPUT — a CTRF (https://ctrf.io) summary so Mayhem/the PATCH grader reads the counts:
#      - writes a CTRF JSON report to ${CTRF_REPORT:-$SRC/ctrf-report.json}, and
#      - prints a one-line `CTRF {...}` marker to stdout (same JSON, compact).
#    Only `results.summary` (with tests/passed/failed/pending/skipped/other) is required.
#    Use the emit_ctrf helper below; it computes tests = passed+failed+skipped and sets the exit
#    code (0 iff failed==0). Map your framework's output to passed/failed/skipped.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${MAYHEM_JOBS:=$(nproc)}"   # build parallelism; env-overridable, falls back to nproc (use -j"$MAYHEM_JOBS")
cd "$SRC"

# emit_ctrf <tool> <passed> <failed> [skipped] [pending] [other]
# Writes a CTRF report (file + stdout `CTRF {...}` marker) and returns non-zero iff failed>0.
emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

# Runs what mayhem/build.sh built (normal flags, build/mayhem-test):
#  1. upstream's golden test (Makefile target test-utfmapping): test_utf_mapping's
#     stdout+stderr must equal test/test_utf_mapping.output;
#  2. txp_oracle over each known input in mayhem/oracle/cases: the decoded editor
#     commands, encoding, font map, TFM metrics, DVI pages and SyncTeX index must
#     equal mayhem/oracle/expected/<case>.out.
#  3. upstream's CI tests (.github/workflows/ci.yml, ubuntu-24.04 job) against
#     TeX Live, over upstream's own `make all` build (build/texpresso,
#     build/texpresso-xetex), each its own counted test. test-rerun greps the
#     frontend's stderr for the rerun commands' messages and a finishing pass;
#     test-register / test-lookup-file grep the protocol output for the
#     deferred/failed lookup-file messages. Those two poll every 0.5 s under a
#     WATCHDOG_TIMEOUT kill-switch (60 s by default); it is raised to 600 s here
#     so a slow grading host can't fail them, only a real hang. Not run:
#     test-tectonic, test-texpresso-tectonic and fill-tectonic-cache (Tectonic
#     downloads its bundle over the network; the image has no tectonic).
TB="$SRC/build/mayhem-test"
for bin in "$TB/test_utf_mapping" "$TB/txp_oracle" "$SRC/build/texpresso" "$SRC/build/texpresso-xetex"; do
  [ -x "$bin" ] || { echo "missing $bin: run mayhem/build.sh first" >&2; emit_ctrf "texpresso-golden" 0 1; exit 1; }
done

passed=0 failed=0
OUT=$(mktemp "${TMPDIR:-/tmp}/txp-test.XXXXXX")
trap 'rm -f "$OUT"' EXIT
check() { # check <name> <expected file>   (actual output already in $OUT)
  if [ -s "$OUT" ] && diff -u "$2" "$OUT" >/dev/null 2>&1; then
    echo "PASS $1"; passed=$((passed + 1))
  else
    echo "FAIL $1"; diff -u "$2" "$OUT" | head -20; failed=$((failed + 1))
  fi
}

"$TB/test_utf_mapping" > "$OUT" 2>&1
check utf_mapping "$SRC/test/test_utf_mapping.output"

cd "$SRC/mayhem/oracle/cases"
for c in "sexp commands.sexp" "json commands.json" "enc test.enc" "map test.map" \
         "tfm tiny.tfm" "dvi one-page.dvi" "dvi two-pages.dvi" "synctex simple.synctex"; do
  set -- $c
  "$TB/txp_oracle" "$1" "$2" > "$OUT" 2>/dev/null
  check "$1:$2" "$SRC/mayhem/oracle/expected/$2.out"
done
cd "$SRC"

for t in test-texlive test-texpresso test-texpresso-texlive test-open-base64 \
         test-stream test-rerun test-register test-lookup-file; do
  if WATCHDOG_TIMEOUT=600 make --no-print-directory "$t" > "$OUT" 2>&1; then
    echo "PASS $t"; passed=$((passed + 1))
  else
    echo "FAIL $t"; tail -30 "$OUT"; failed=$((failed + 1))
  fi
done

emit_ctrf "texpresso-golden" "$passed" "$failed"
