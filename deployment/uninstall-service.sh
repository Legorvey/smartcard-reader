#!/bin/sh
# Stops, disables, and removes the smartcard-reader systemd service.
set -eu

REMOVE_APP=0
for ARG in "$@"; do
    case "$ARG" in
        --purge)
            REMOVE_APP=1
            ;;
        -h|--help)
            echo "Usage: $0 [--purge]"
            echo "Note: /etc/default/smartcard-reader is preserved unless removed manually."
            exit 0
            ;;
        *)
            echo "[ERROR] Unknown option: $ARG" >&2
            echo "Usage: $0 [--purge]" >&2
            exit 2
            ;;
    esac
done

if [ "$(id -u)" -ne 0 ]; then
    echo "[ERROR] Must run as root." >&2
    exit 1
fi

UNIT_DST="/etc/systemd/system/smartcard-reader.service"
INSTALL_DIR="/opt/smartcard-reader"

if systemctl list-unit-files smartcard-reader.service >/dev/null 2>&1; then
    systemctl stop smartcard-reader.service || true
    systemctl disable smartcard-reader.service || true
fi

if [ -f "$UNIT_DST" ]; then
    rm -f "$UNIT_DST"
fi

systemctl daemon-reload
systemctl reset-failed smartcard-reader.service 2>/dev/null || true

if [ "$REMOVE_APP" -eq 1 ] && [ -d "$INSTALL_DIR" ]; then
    rm -rf "$INSTALL_DIR"
fi

echo "[OK] Rollback complete."
