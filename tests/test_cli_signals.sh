#!/usr/bin/env bash
set -euo pipefail

BIN="${1:-./build-native/smartcard-reader-native}"
TMP_DIR="$(mktemp -d /tmp/scmon-cli-test.XXXXXX)"
trap 'rm -rf "$TMP_DIR"' EXIT

echo "Running CLI signal, validation & log-file tests on $BIN..."

expect_exit_2() {
    local label="$1"
    shift
    local out_file="$TMP_DIR/out_${label}.txt"
    local err_file="$TMP_DIR/err_${label}.txt"
    if "$BIN" "$@" >"$out_file" 2>"$err_file"; then
        echo "[FAIL] ${label}: expected exit 2, got 0"
        exit 1
    else
        local rc=$?
        if [ "$rc" -ne 2 ]; then
            echo "[FAIL] ${label}: expected exit 2, got $rc"
            cat "$err_file"
            exit 1
        fi
    fi
}

expect_exit_2 "invalid_log_file" --log-file /nonexistent_dir_scmon_test/out.log
echo "[PASS] invalid_log_file_exit_2"

expect_exit_2 "unknown_trailing_flag" --foo
grep -q "Unknown option: --foo" "$TMP_DIR/err_unknown_trailing_flag.txt" || {
    echo "[FAIL] unknown_trailing_flag: unexpected error message"
    cat "$TMP_DIR/err_unknown_trailing_flag.txt"
    exit 1
}
grep -q "Usage:" "$TMP_DIR/err_unknown_trailing_flag.txt" || {
    echo "[FAIL] unknown_trailing_flag: usage should be printed to stderr"
    exit 1
}
if [ -s "$TMP_DIR/out_unknown_trailing_flag.txt" ]; then
    echo "[FAIL] unknown_trailing_flag: stdout should be empty on parse error"
    cat "$TMP_DIR/out_unknown_trailing_flag.txt"
    exit 1
fi
echo "[PASS] unknown_trailing_flag"

expect_exit_2 "present_ms_upper_bound" --present-ms 60001
expect_exit_2 "present_ms_non_numeric" --present-ms abc
expect_exit_2 "present_ms_overflow" --present-ms 9999999999999999999999999
expect_exit_2 "empty_reader_match" --reader-match ""
expect_exit_2 "missing_value" --poll-ms
echo "[PASS] cli_validation_edge_cases"

for SIG in INT TERM HUP; do
    OUT_FILE="$TMP_DIR/stdout_${SIG}.log"
    LOG_FILE="$TMP_DIR/app_${SIG}.log"

    "$BIN" --log-file "$LOG_FILE" --retry-ms 100 --poll-ms 50 >"$OUT_FILE" 2>&1 &
    PID=$!

    READY=0
    for _ in $(seq 1 60); do
        if [ -f "$LOG_FILE" ] && grep -q "Press Ctrl+C" "$LOG_FILE"; then
            READY=1
            break
        fi
        sleep 0.05
    done

    if [ "$READY" -ne 1 ]; then
        echo "[FAIL] Process did not become ready before SIG${SIG}"
        kill -9 "$PID" 2>/dev/null || true
        cat "$OUT_FILE"
        exit 1
    fi

    kill "-${SIG}" "$PID"

    DEAD=0
    for _ in $(seq 1 30); do
        if ! kill -0 "$PID" 2>/dev/null; then
            DEAD=1
            break
        fi
        sleep 0.1
    done

    if [ "$DEAD" -ne 1 ]; then
        echo "[FAIL] Process did not exit within 3s after SIG${SIG}"
        kill -9 "$PID" 2>/dev/null || true
        exit 1
    fi

    RC=0
    wait "$PID" || RC=$?
    if [ "$RC" -ne 0 ]; then
        echo "[FAIL] Expected exit 0 after SIG${SIG}, got $RC"
        cat "$OUT_FILE"
        exit 1
    fi

    for TARGET in "$OUT_FILE" "$LOG_FILE"; do
        grep -q "Stop requested by SIG${SIG}" "$TARGET" || {
            echo "[FAIL] Missing stop signal line in $TARGET for SIG${SIG}"
            cat "$TARGET"
            exit 1
        }
        grep -q -- "--- Session Summary ---" "$TARGET" || {
            echo "[FAIL] Missing Session Summary in $TARGET for SIG${SIG}"
            cat "$TARGET"
            exit 1
        }
        if ! grep -Eq "\[OK\] (PC/SC context released|Clean shutdown)" "$TARGET"; then
            echo "[FAIL] Missing clean shutdown line in $TARGET for SIG${SIG}"
            cat "$TARGET"
            exit 1
        fi
    done

    echo "[PASS] graceful_stop_SIG${SIG}"
done

echo "CLI signal, validation & log-file summary: 6/6 groups passed"
