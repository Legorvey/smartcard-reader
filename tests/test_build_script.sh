#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_SCRIPT="$PROJECT_DIR/scripts/build.sh"

TMP_ROOT="$(mktemp -d /tmp/smartcard-reader-build-test.XXXXXX)"
cleanup() {
    rm -rf "$TMP_ROOT"
}
trap cleanup EXIT

PASS=0
FAIL=0

assert_rejected() {
    local name="$1"
    local candidate="$2"
    if WSL_BUILD_DIR="$candidate" bash "$BUILD_SCRIPT" --validate-workspace >/dev/null 2>&1; then
        echo "[FAIL] $name (expected rejection, got exit 0)"
        FAIL=$((FAIL + 1))
    else
        echo "[PASS] $name"
        PASS=$((PASS + 1))
    fi
}

echo "=== Build Script Workspace Safety Tests ==="

# 1. Reject project directory itself
assert_rejected "Reject WSL_BUILD_DIR equal to project dir" "$PROJECT_DIR"
test -f "$PROJECT_DIR/Makefile" && test -f "$PROJECT_DIR/src/main.cpp"

# 2. Reject subdirectory inside project directory
assert_rejected "Reject WSL_BUILD_DIR inside project dir" "$PROJECT_DIR/src"
test -f "$PROJECT_DIR/src/main.cpp"

# 3. Reject parent directory containing project directory
assert_rejected "Reject WSL_BUILD_DIR as parent of project dir" "$(dirname "$PROJECT_DIR")"

# 4. Reject non-empty existing directory without workspace marke
UNMARKED_DIR="$TMP_ROOT/unmarked"
mkdir -p "$UNMARKED_DIR"
echo "keep-me" > "$UNMARKED_DIR/sentinel.txt"
assert_rejected "Reject non-empty dir without workspace marker" "$UNMARKED_DIR"
if [ "$(cat "$UNMARKED_DIR/sentinel.txt")" != "keep-me" ]; then
    echo "[FAIL] Sentinel file was modified or removed"
    exit 1
fi

# 5. Reject directory containing .git
GIT_DIR="$TMP_ROOT/with-git"
mkdir -p "$GIT_DIR/.git"
assert_rejected "Reject dir containing .git" "$GIT_DIR"
test -d "$GIT_DIR/.git"

# 6. Reject symlink
REAL_TARGET="$TMP_ROOT/real-target"
SYMLINK_DIR="$TMP_ROOT/symlink-dir"
mkdir -p "$REAL_TARGET"
ln -s "$REAL_TARGET" "$SYMLINK_DIR"
assert_rejected "Reject symlink WSL_BUILD_DIR" "$SYMLINK_DIR"

# 7. Accept empty directory and allow reuse once marked
VALID_DIR="$TMP_ROOT/valid-workspace"
mkdir -p "$VALID_DIR"
if WSL_BUILD_DIR="$VALID_DIR" bash "$BUILD_SCRIPT" --validate-workspace >/dev/null 2>&1 \
    && [ -f "$VALID_DIR/.smartcard-reader-build-workspace" ] \
    && [ -f "$VALID_DIR/Makefile" ] \
    && WSL_BUILD_DIR="$VALID_DIR" bash "$BUILD_SCRIPT" --validate-workspace >/dev/null 2>&1; then
    echo "[PASS] Accept empty dir, create marker, and allow reuse"
    PASS=$((PASS + 1))
else
    echo "[FAIL] Accept empty dir, create marker, and allow reuse"
    FAIL=$((FAIL + 1))
fi

echo "Summary: ${PASS} passed, ${FAIL} failed"
test "$FAIL" -eq 0
