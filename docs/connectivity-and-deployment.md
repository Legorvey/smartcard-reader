# Connectivity and Deployment

## Direct Ethernet Setup (Example RFC 5737 Addresses)

During bench development, the target SBC connects directly to the operator laptop over Ethernet with no default gateway on the wired interface (keeping Wi-Fi untouched for internet access).

Replace the example RFC 5737 addresses below with your lab configuration:

- Laptop wired adapter: `192.0.2.10/24` (no default gateway)
- Target SBC static IP: `192.0.2.20` (SSH on TCP port `22`)

Always look up the Windows Ethernet adapter by alias rather than assuming a fixed `ifIndex`, because interface indices can change across reboots.

## Legacy SCP Requirement

Buildroot targets that provide `/bin/scp` without an SFTP subsystem reject default OpenSSH `scp` with:

```text
subsystem request failed on channel 0
```

Pass uppercase `-O` to use legacy SCP mode:

```bash
scp -O build-arm/smartcard-reader-arm root@192.0.2.20:/tmp/smartcard-reader-test/
```

## PowerShell Deployment Helper

On Windows PowerShell 5.1, `scripts/deploy-target.ps1` automates connectivity checks, SHA256-verified staging, deployment, remote verification, interactive runs, process/log inspection, and log retrieval:

```powershell
.\scripts\deploy-target.ps1 -Action Check     -TargetHost 192.0.2.20 -SourceIP 192.0.2.10
.\scripts\deploy-target.ps1 -Action Deploy    -TargetHost 192.0.2.20 -SourceIP 192.0.2.10
.\scripts\deploy-target.ps1 -Action Verify    -TargetHost 192.0.2.20 -SourceIP 192.0.2.10
.\scripts\deploy-target.ps1 -Action Run       -TargetHost 192.0.2.20 -SourceIP 192.0.2.10 -ExtraArgs "-v"
.\scripts\deploy-target.ps1 -Action Inspect   -TargetHost 192.0.2.20 -SourceIP 192.0.2.10
.\scripts\deploy-target.ps1 -Action FetchLogs -TargetHost 192.0.2.20 -SourceIP 192.0.2.10
```

Notes:
- Passwords are never stored or passed on the command line; SSH/SCP prompts interactively.
- `Run` executes `exec ./smartcard-reader-arm --log-file <path>` directly over `ssh -t` (no `tee` pipe), so `Ctrl+C` delivers `SIGINT` straight to the application and flushes the session summary to both stdout and disk.
- `FetchLogs` stages remote logs into a space-free temporary directory without a trailing backslash before copying to the destination directory via PowerShell, preventing Windows `scp.exe -O` quote-escaping failures.
- All remote paths and binary names are validated and POSIX single-quote escaped before constructing SSH commands.
- Temporary runs live under `/tmp/` (volatile tmpfs). For persistent `systemd` deployment templates, see [../deployment/deployment-guide.md](../deployment/deployment-guide.md).

## CLI Options

```bash
./build-native/smartcard-reader-native [options]
```

| Flag | Default | Description |
|---|---|---|
| `--present-ms <ms>` | `500` | Stable card-present threshold (`0..60000`) |
| `--removal-ms <ms>` | `2000` | Continuous card-empty threshold before rearming (`0..60000`) |
| `--poll-ms <ms>` | `100` | `SCardGetStatusChange` poll timeout (`10..5000`) |
| `--retry-ms <ms>` | `1000` | Initial reconnect backoff delay (`100..60000`, capped at `max(5000, retry-ms)`) |
| `--reader-match <str>` | `5122CL` | Reader substring match, or `auto` for a sole enumerated reader |
| `--log-file <path>` | off | Write identical flushed output and summary to a file |
| `-v`, `--verbose` | off | Show raw PC/SC transitions, bounces, mute changes, and discontinuities |
| `--debug` | off | Implies `--verbose` and logs low-level state flags and backoff delays |
| `--version` | - | Print version string and exit `0` |
| `-h`, `--help` | - | Print usage text and exit `0` |
