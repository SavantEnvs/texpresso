#!/usr/bin/env bash
#
# mayhem/build.sh — texpresso fuzz harnesses + functional oracle.
#
# texpresso's own parsers (src/dvi = libmydvi, and the frontend's incdvi,
# editor-protocol and synctex parsers) are compiled straight from source with
# $SANITIZER_FLAGS $DEBUG_FLAGS and linked with each libFuzzer harness in
# mayhem/harnesses/ (and once more with $STANDALONE_FUZZ_MAIN as a reproducer).
# mupdf/freetype come from apt.
# The oracle (upstream's test/test_utf_mapping.c plus mayhem/oracle/txp_oracle.c)
# is built separately with normal flags into build/mayhem-test, and upstream's
# own `make all` (libcommon, the SDL2 frontend build/texpresso and the XeTeX
# engine build/texpresso-xetex) is built with its normal flags (its generated
# Makefile.config: gcc -O2) for test.sh's runs of upstream's CI tests.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${STANDALONE_FUZZ_MAIN:=/opt/mayhem/StandaloneFuzzTargetMain.c}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"

DVI_SRCS="dvi_context dvi_interp dvi_prim dvi_special dvi_scratch dvi_fonttable dvi_resmanager
          tex_tfm tex_fontmap tex_vf tex_enc vstack pdf_lexer"
FRONT_SRCS="incdvi prot_parser sexp_parser json_parser editor synctex myabort"
COMMON_SRCS="utils tectonic_provider texlive_provider"
INCS="-I$SRC/src/dvi -I$SRC/src/frontend -I$SRC/src/include $(pkg-config --cflags freetype2)"
LIBS="-lmupdf $(pkg-config --libs freetype2 harfbuzz) -ljpeg -lz -lm"

# compile_all <outdir> <cflags...>: every project source into <outdir>/*.o (in parallel)
compile_all() {
  local out="$1"; shift
  mkdir -p "$out"
  local f n=0
  for f in $(for s in $DVI_SRCS; do echo "src/dvi/$s.c"; done; for s in $FRONT_SRCS; do echo "src/frontend/$s.c"; done; for s in $COMMON_SRCS; do echo "src/common/$s.c"; done); do
    # shellcheck disable=SC2086
    $CC "$@" $INCS -c "$f" -o "$out/$(basename "$f" .c).o" &
    n=$((n + 1))
    if [ "$n" -ge "$MAYHEM_JOBS" ]; then wait -n; n=$((n - 1)); fi
  done
  while [ "$n" -gt 0 ]; do wait -n; n=$((n - 1)); done
}

# 1) Sanitized project objects, with SanCov (-fsanitize=fuzzer-no-link) so the
#    fuzzed code, not just the harness, reports coverage.
# UBSan's shift-base check is relaxed (ASan and the rest of UBSan stay halting):
# src/dvi/intcodec.h reads big-endian signed integers as (b0 << 24) | ..., which
# is UB for any negative value, and every DVI file carries one (the first
# BOP's back-pointer is -1), so every input would stop at the same report.
UBSAN_RELAX="-fno-sanitize=shift-base"
FZ=build/mayhem-fuzz
rm -f "$FZ"/*.o
compile_all "$FZ" $SANITIZER_FLAGS $UBSAN_RELAX $DEBUG_FLAGS -O1 -fsanitize=fuzzer-no-link
OBJS=$(for s in $DVI_SRCS $FRONT_SRCS $COMMON_SRCS; do printf '%s ' "$FZ/$s.o"; done)
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$FZ/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$FZ/standalone_main.o"

# 2) Harnesses: name -> source [+ extra cflags]
build_harness() {
  local name="$1" src="$2"; shift 2
  $CC $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link $INCS "$@" -c "mayhem/harnesses/$src" -o "$FZ/$name.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$FZ/$name.o" $OBJS "$FZ/lsan_off.o" $LIBS -o "/mayhem/$name"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link "$FZ/standalone_main.o" "$FZ/$name.o" $OBJS "$FZ/lsan_off.o" $LIBS -o "/mayhem/$name-standalone"
}
build_harness fuzz_dvi           fuzz_dvi.c
build_harness fuzz_protocol_sexp fuzz_protocol.c -DPROTOCOL_JSON=0
build_harness fuzz_protocol_json fuzz_protocol.c -DPROTOCOL_JSON=1
build_harness fuzz_tex_enc       fuzz_tex_enc.c
build_harness fuzz_tex_tfm       fuzz_tex_tfm.c
build_harness fuzz_tex_vf        fuzz_tex_vf.c
build_harness fuzz_tex_fontmap   fuzz_tex_fontmap.c
build_harness fuzz_synctex       fuzz_synctex.c

# 3) Oracle build, normal flags (no sanitizers)
TB=build/mayhem-test
rm -f "$TB"/*.o
compile_all "$TB" -O2 $COVERAGE_FLAGS
TOBJS=$(for s in $DVI_SRCS $FRONT_SRCS $COMMON_SRCS; do printf '%s ' "$TB/$s.o"; done)
$CC -O2 $COVERAGE_FLAGS $INCS -c mayhem/oracle/txp_oracle.c -o "$TB/txp_oracle.o"
$CXX $COVERAGE_FLAGS "$TB/txp_oracle.o" $TOBJS $LIBS -o "$TB/txp_oracle"
# Upstream's golden test (Makefile target test-utfmapping). It includes
# "../src/utf_mapping.h", a path from before the header moved to src/frontend;
# mayhem/oracle/src/utf_mapping.h forwards to it (found via -I mayhem/oracle/inc/..).
$CC -O2 $COVERAGE_FLAGS -I"$SRC/mayhem/oracle/inc" test/test_utf_mapping.c -o "$TB/test_utf_mapping"
# 4) Upstream's own build, its normal flags (Makefile.config from `make config`).
# `make all` runs `common texpresso texpresso-xetex` in one sub-make, and the
# frontend's rule for libcommon.a re-enters src/common, so with -j the two
# would race on the same archive: build libcommon first, then the rest, then
# `make all` itself (a no-op by then that prints upstream's banner).
make -j"$MAYHEM_JOBS" common
make -j"$MAYHEM_JOBS" texpresso texpresso-xetex
make all

# Pre-generate the TeX Live XeTeX format cache ($XDG_CACHE_HOME or
# $HOME/.cache/texpresso/format, src/common/utils.c) that the engine otherwise
# builds on its first -texlive run, so test.sh's upstream tests start warm.
# Run in a scratch dir: the engine writes simple.{aux,log,xdv} into its cwd.
FMT_TMP=$(mktemp -d "${TMPDIR:-/tmp}/txp-fmt.XXXXXX")
(cd "$FMT_TMP" && "$SRC/build/texpresso-xetex" -texlive "$SRC/test/simple.tex" >/dev/null)
rm -rf "$FMT_TMP"

echo "build.sh: done"
