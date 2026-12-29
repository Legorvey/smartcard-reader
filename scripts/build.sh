#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
LOG_DIR="$PROJECT_DIR/logs"

if [ "$#" -gt 1 ]; then
    echo "[ERROR] Too many arguments." >&2
    echo "Usage: $0 [--arm | --validate-workspace | -h | --help]" >&2
    exit 2
fi

TARGET=""
VALIDATE_ONLY=0
case "${1:-}" in
    "")
        TARGET="all"
        ;;
    --arm)
        TARGET="all-arm"
        ;;
    --validate-workspace)
        VALIDATE_ONLY=1
        ;;
    -h|--help)
        echo "Usage: $0 [--arm | --validate-workspace | -h | --help]"
        exit 0
        ;;
    *)
        echo "[ERROR] Unknown option: $1" >&2
        echo "Usage: $0 [--arm | --validate-workspace | -h | --help]" >&2
        exit 2
        ;;
esac

WORKSPACE_MARKER=".smartcard-reader-build-workspace"

validate_build_dir() {
    local candidate="$1"
    local canon_project canon_build canon_home

    if [ -L "$candidate" ]; then
        echo "[ERROR] Refusing WSL_BUILD_DIR: symlink is not allowed: $candidate" >&2
        return 1
    fi

    if [ -e "$candidate" ] && [ ! -d "$candidate" ]; then
        echo "[ERROR] Refusing WSL_BUILD_DIR: path exists and is not a directory: $candidate" >&2
        return 1
    fi

    canon_project="$(realpath -m "$PROJECT_DIR")"
    canon_build="$(realpath -m "$candidate")"
    canon_home="$(realpath -m "${HOME:-/nonexistent}")"

    if [ "$canon_build" = "/" ]; then
        echo "[ERROR] Refusing WSL_BUILD_DIR: cannot use root directory /" >&2
        return 1
    fi

    if [ "$canon_build" = "$canon_home" ]; then
        echo "[ERROR] Refusing WSL_BUILD_DIR: cannot use HOME directory: $canon_home" >&2
        return 1
    fi

    if [ "$canon_build" = "$canon_project" ]; then
        echo "[ERROR] Refusing WSL_BUILD_DIR: cannot equal project directory: $canon_project" >&2
        return 1
    fi

    case "$canon_build" in
        "$canon_project"/*)
            echo "[ERROR] Refusing WSL_BUILD_DIR: cannot be inside project directory: $canon_build" >&2
            return 1
            ;;
    esac

    case "$canon_project" in
        "$canon_build"/*)
            echo "[ERROR] Refusing WSL_BUILD_DIR: cannot be a parent of project directory: $canon_build" >&2
            return 1
            ;;
    esac

    if [ -e "$candidate/.git" ]; then
        echo "[ERROR] Refusing WSL_BUILD_DIR: directory contains .git: $candidate" >&2
        return 1
    fi

    if [ -d "$candidate" ] && [ -n "$(ls -A "$candidate" 2>/dev/null)" ] && [ ! -f "$candidate/$WORKSPACE_MARKER" ]; then
        echo "[ERROR] Refusing WSL_BUILD_DIR: non-empty directory missing $WORKSPACE_MARKER marker: $candidate" >&2
        return 1
    fi

    return 0
}

# When running from a WSL /mnt/* Windows mount (9p/drvfs), stage into a fast
# Linux-native build workspace so POSIX exec permissions and builds work cleanly.
WORK_DIR="$PROJECT_DIR"
CLEANUP_WORK_DIR=""
if [[ "$PROJECT_DIR" == /mnt/* ]] || [ -n "${WSL_BUILD_DIR:-}" ]; then
    if [ -n "${WSL_BUILD_DIR:-}" ]; then
        validate_build_dir "$WSL_BUILD_DIR"
        WORK_DIR="$WSL_BUILD_DIR"
        mkdir -p "$WORK_DIR"
    else
        WORK_DIR="$(mktemp -d /tmp/smartcard-reader-build.XXXXXX)"
        CLEANUP_WORK_DIR="$WORK_DIR"
    fi
    cleanup() {
        if [ -n "$CLEANUP_WORK_DIR" ] && [ -d "$CLEANUP_WORK_DIR" ]; then
            rm -rf "$CLEANUP_WORK_DIR"
        fi
    }
    trap cleanup EXIT

    touch "$WORK_DIR/$WORKSPACE_MARKER"
    if [ ! -f "$WORK_DIR/$WORKSPACE_MARKER" ]; then
        echo "[ERROR] Failed to verify build workspace marker in $WORK_DIR" >&2
        exit 1
    fi

    rm -rf "$WORK_DIR/src" "$WORK_DIR/tests" "$WORK_DIR/scripts"
    cp -a "$PROJECT_DIR/Makefile" "$PROJECT_DIR/src" "$PROJECT_DIR/tests" "$PROJECT_DIR/scripts" "$WORK_DIR/"
    chmod +x "$WORK_DIR/scripts/"*.sh "$WORK_DIR/scripts/"*.py "$WORK_DIR/tests/"*.sh "$WORK_DIR/tests/"*.py 2>/dev/null || true
fi

if [ "$VALIDATE_ONLY" -eq 1 ]; then
    echo "[OK] Workspace validated: $WORK_DIR"
    exit 0
fi

mkdir -p "$LOG_DIR"
TIMESTAMP="$(date +%Y%m%d_%H%M%S)"
LOG_FILE="$LOG_DIR/build-${TIMESTAMP}.log"

cd "$WORK_DIR"

{
    echo "=== Smart Card Reader Monitor Build & Verification ==="
    echo "Timestamp  : $TIMESTAMP"
    echo "Source Dir : $PROJECT_DIR"
    echo "Build Dir  : $WORK_DIR"
    echo "Target     : $TARGET"
    make info
    make "$TARGET"
    if [ "$WORK_DIR" != "$PROJECT_DIR" ] && [ "$TARGET" = "all-arm" ]; then
        mkdir -p "$PROJECT_DIR/build-arm"
        cp -f "$WORK_DIR/build-arm/smartcard-reader-arm" "$WORK_DIR/build-arm/smartcard-reader-arm.sha256" "$PROJECT_DIR/build-arm/"
        echo "[OK] Copied ARM binary and checksum to $PROJECT_DIR/build-arm/"
    fi
    echo "=== Build & Verification PASSED ==="
} 2>&1 | tee "$LOG_FILE"
