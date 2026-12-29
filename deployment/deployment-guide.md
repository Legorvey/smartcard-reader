# Persistent Deployment Guide (systemd)

Status: staged template only. Autonomous boot operation has not yet been tested on target hardware.

## Target Layout

- Binary: `/opt/smartcard-reader/bin/smartcard-reader` (`0755`)
- Checksum: `/opt/smartcard-reader/bin/smartcard-reader.sha256` (`0644`)
- Environment overrides: `/etc/default/smartcard-reader` (`0644`)
- systemd unit: `/etc/systemd/system/smartcard-reader.service` (`0644`)

## Service Configuration Notes

- `After=pcscd.socket pcscd.service multi-user.target` and `Wants=pcscd.socket` handle startup ordering.
- `StartLimitIntervalSec=60` and `StartLimitBurst=5` live in `[Unit]`.
- `Restart=always` and `RestartSec=3` recover from unexpected crashes, while the application internally retries reader discovery and `pcscd` outages with capped backoff (`1s` to `5s`).
- Hardening directives restrict filesystem, network, and address family access (`PrivateNetwork=yes`, `RestrictAddressFamilies=AF_UNIX`, `ProtectSystem=strict`, `ProtectHome=yes`, `PrivateTmp=yes`, `NoNewPrivileges=yes`).
- Logs go to `journald` with identifier `smartcard-reader`. Check `SystemMaxUse` / `RuntimeMaxUse` on flash-constrained targets.

Running as an unprivileged service user is recommended where target `pcscd` socket permissions permit it.

## Install

```sh
chmod u+x install-service.sh uninstall-service.sh
./install-service.sh --confirm ./smartcard-reader-arm ./smartcard-reader-arm.sha256
```

## Verify

```sh
systemctl status smartcard-reader.service --no-pager
journalctl -u smartcard-reader.service -n 50 --no-pager
```

Before relying on unattended operation, test card detection after closing SSH, after USB unplug/replug, and after a controlled reboot.

## Rollback

```sh
./uninstall-service.sh          # Stop, disable, remove unit
./uninstall-service.sh --purge  # Also remove /opt/smartcard-reader
```
