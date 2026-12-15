#!/usr/bin/env bash
# mayhem/build.sh — build FluidNC's fuzz targets and its unit tests.
#
#   /mayhem/fluidnc_sim             the Linux simulator (upstream's posix build of the whole firmware
#                                   core) with a file-input main (mayhem/sim/sim_main.cpp); AFL-
#                                   instrumented, ASan+UBSan. Targets: sim-gcode, sim-settings, sim-config.
#   /mayhem/fuzz_http_command       libFuzzer harness for WebUI::parse_http_command (+ -standalone).
#   .pio/mayhem-build/unittests/program   upstream's googletest unit tests (normal flags) for test.sh.
#
# PlatformIO drives the simulator and unit-test builds with mayhem/platformio.ini (pio -c), reading
# its platform, tools and every lib_dep from /opt/toolchains/pio, which the Dockerfile pre-fills:
# this script needs no network.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${PLATFORMIO_CORE_DIR:=/opt/toolchains/pio/core}"
export PLATFORMIO_CORE_DIR
PIO=/opt/toolchains/pio/venv/bin/pio
export PLATFORMIO_SETTING_ENABLE_TELEMETRY=no PLATFORMIO_SETTING_CHECK_PLATFORMIO_INTERVAL=36500 \
       PLATFORMIO_SETTING_CHECK_PRUNE_SYSTEM_THRESHOLD=0 PLATFORMIO_NO_ANSI=1

cd "$SRC"
PIOCONF="$SRC/mayhem/platformio.ini"

# 1) The simulator, AFL-instrumented, with the sanitizers on the whole firmware core and its libs.
#    AFL_LLVM_INSTRUMENT=CLASSIC: the default PCGUARD mode gives every edge its own map slot, and
#    this binary has ~105k edges; the forkserver then demands AFL_MAP_SIZE > 64k and aborts with
#    FS_ERROR_MAP_SIZE under a fuzzer that does not set it (Mayhem's AFL did not: 0 edges). CLASSIC
#    hashes edges into the fixed 64k map, which every AFL front end accepts.
AFL_LLVM_INSTRUMENT=CLASSIC PIO_CC=afl-clang-fast PIO_CXX=afl-clang-fast++ \
EXTRA_CCFLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS" EXTRA_LINKFLAGS="$SANITIZER_FLAGS" \
    "$PIO" run -d "$SRC" -c "$PIOCONF" -e fuzzsim -j "$MAYHEM_JOBS"
cp -f .pio/mayhem-build/fuzzsim/program /mayhem/fluidnc_sim

# 2) libFuzzer harness for the $HTTP/Command value parser (+ standalone reproducer).
HFLAGS=(-std=c++17 -I"$SRC/FluidNC/src" -I"$SRC/FluidNC/capture")
HSRC=("$SRC/mayhem/harnesses/fuzz_http_command.cpp" "$SRC/FluidNC/src/WebUI/HttpCommandParser.cpp"
      "$SRC/FluidNC/src/string_util.cpp" "$SRC/mayhem/lsan_off.cc")
# shellcheck disable=SC2086
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "${HFLAGS[@]}" "${HSRC[@]}" -o /mayhem/fuzz_http_command
# shellcheck disable=SC2086
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o /tmp/standalone_main.o
# shellcheck disable=SC2086
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS "${HFLAGS[@]}" "${HSRC[@]}" /tmp/standalone_main.o -o /mayhem/fuzz_http_command-standalone

# 3) Upstream's unit tests (env:tests equivalent), normal flags; mayhem/test.sh runs them.
PIO_CC=clang PIO_CXX=clang++ EXTRA_CCFLAGS="$COVERAGE_FLAGS" EXTRA_LINKFLAGS="$COVERAGE_FLAGS" \
    "$PIO" test -d "$SRC" -c "$PIOCONF" -e unittests --without-uploading --without-testing
test -x .pio/mayhem-build/unittests/program
