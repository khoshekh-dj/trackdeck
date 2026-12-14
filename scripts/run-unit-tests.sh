#!/bin/sh
# Builds and runs the unit test suites, the same way locally and in CI.
#
#   scripts/run-unit-tests.sh [plain|werror|sanitize] [build-dir]
#
#   plain     normal build (qmake already compiles with -Wall -Wextra)
#   werror    any compiler warning fails the build
#   sanitize  AddressSanitizer + UndefinedBehaviorSanitizer: memory errors and
#             undefined behaviour stop the test with a report; on Linux, leaks too
#
# The build dir defaults to a new temporary folder. Exits non-zero if any suite
# fails to build or fails a test.
set -e

MODE=${1:-plain}
SRC=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${2:-$(mktemp -d)}
QMAKE=${QMAKE:-qmake}
JOBS=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)

SUITES="testTrackAnalyzer testBpmDetector testKeyDetector testTrackCache testWaveformCache
testTrackScanner testTagEditor testTrash testWaveformBuilder testPlaybackEngine"

case "$MODE" in
    plain) set -- ;;
    werror) set -- "QMAKE_CXXFLAGS+=-Werror" "QMAKE_CFLAGS+=-Werror" ;;
    sanitize)
        set -- "CONFIG+=sanitizer sanitize_address sanitize_undefined" \
            "QMAKE_CXXFLAGS+=-fno-omit-frame-pointer -fno-sanitize-recover=undefined" \
            "QMAKE_CFLAGS+=-fno-omit-frame-pointer -fno-sanitize-recover=undefined"
        # leak checking only exists on Linux; the suppressions are leaks inside
        # GStreamer, GLib and fontconfig, which keep some memory until exit
        case "$(uname -s)" in
            Linux) leaks="detect_leaks=1" ;;
            *) leaks="detect_leaks=0" ;;
        esac
        export ASAN_OPTIONS="$leaks:abort_on_error=0:strict_string_checks=1"
        export LSAN_OPTIONS="suppressions=$SRC/tests/lsan.supp:print_suppressions=0"
        export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"
        ;;
    *) echo "usage: $0 [plain|werror|sanitize] [build-dir]" >&2; exit 2 ;;
esac

# Windows (MSYS2): one release build in the build folder, not release/ and debug/
case "$(uname -s)" in
    MINGW* | MSYS* | CYGWIN*) set -- "$@" "CONFIG-=debug_and_release" "CONFIG+=release" ;;
esac

export QT_QPA_PLATFORM=offscreen
mkdir -p "$BUILD"
failed=""
for t in $SUITES; do
    mkdir -p "$BUILD/$t"
    # qmake's output goes in the log too: a missing pkg-config package fails there
    if ! (cd "$BUILD/$t" && "$QMAKE" "$SRC/tests/$t.pro" "$@" >build.log 2>&1 && make -j"$JOBS" >>build.log 2>&1); then
        echo "== $t: BUILD FAILED"
        grep -E "error|warning|ERROR|not found" "$BUILD/$t/build.log" | head -20
        failed="$failed $t"
        continue
    fi
    [ -n "$GITHUB_ACTIONS" ] && echo "::group::$t"
    # results go to a file as well, then printed: on Windows QtTest's own output doesn't
    # always reach a CI log
    if (cd "$BUILD/$t" && ./$t -o "$t.txt,txt" -o -,txt); then
        result=passed
    else
        result=FAILED
        failed="$failed $t"
        grep -E "^(FAIL|XPASS)|^   (Actual|Expected|Loc)|Totals" "$BUILD/$t/$t.txt" 2>/dev/null || true
    fi
    [ -n "$GITHUB_ACTIONS" ] && echo "::endgroup::"
    echo "== $t: $result"
done

if [ -n "$failed" ]; then
    echo "Failed ($MODE):$failed"
    exit 1
fi
echo "All suites passed ($MODE)"
