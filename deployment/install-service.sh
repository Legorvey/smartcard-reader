#!/bin/sh
# Installs the smartcard-reader systemd service.
# Requires explicit --confirm after target validation and approval.
set -eu

if [ "$(id -u)" -ne 0 ]; then
    echo "[ERROR] Must run as root." >&2
    exit 1
fi

if [ "${1:-}" != "--confirm" ]; then
    echo "Refusing to install persistent service without --confirm." >&2
    echo "Usage: $0 --confirm <path-to-binary> <path-to-sha256-file>" >&2
    exit 2
fi

BIN_SRC="${2:-./smartcard-reader-arm}"
SHA_SRC="${3:-${BIN_SRC}.sha256}"
UNIT_SRC="$(dirname "$0")/smartcard-reader.service"
INSTALL_DIR="/opt/smartcard-reader"
BIN_DST="$INSTALL_DIR/bin/smartcard-reader"
UNIT_DST="/etc/systemd/system/smartcard-reader.service"
ENV_DST="/etc/default/smartcard-reader"

if [ ! -f "$BIN_SRC" ] || [ ! -f "$SHA_SRC" ] || [ ! -f "$UNIT_SRC" ]; then
    echo "[ERROR] Required binary, checksum file, or service unit missing." >&2
    exit 1
fi

EXPECTED="$(awk '{print $1}' "$SHA_SRC" | head -n 1 | tr 'A-F' 'a-f')"
case "$EXPECTED" in
    *[!0-9a-f]*|"")
        echo "[ERROR] Invalid SHA256 value in $SHA_SRC" >&2
        exit 1
        ;;
esac
if [ "${#EXPECTED}" -ne 64 ]; then
    echo "[ERROR] Expected 64-character SHA256 hex digest in $SHA_SRC" >&2
    exit 1
fi

ACTUAL="$(sha256sum "$BIN_SRC" | awk '{print $1}' | tr 'A-F' 'a-f')"
if [ "$EXPECTED" != "$ACTUAL" ]; then
    echo "[ERROR] SHA256 mismatch! expected=$EXPECTED actual=$ACTUAL" >&2
    exit 1
fi

mkdir -p "$INSTALL_DIR/bin" "$(dirname "$UNIT_DST")" "$(dirname "$ENV_DST")"
install -m 0755 "$BIN_SRC" "$BIN_DST"
printf '%s  %s\n' "$ACTUAL" "$(basename "$BIN_DST")" > "$INSTALL_DIR/bin/smartcard-reader.sha256"
chmod 0644 "$INSTALL_DIR/bin/smartcard-reader.sha256"
install -m 0644 "$UNIT_SRC" "$UNIT_DST"

if [ ! -f "$ENV_DST" ]; then
    printf 'READER_OPTS="--present-ms 500 --removal-ms 2000 --retry-ms 1000 --reader-match 5122CL"\n' > "$ENV_DST"
    chmod 0644 "$ENV_DST"
fi

systemctl daemon-reload
systemctl enable smartcard-reader.service
systemctl restart smartcard-reader.service
systemctl status smartcard-reader.service --no-pager
