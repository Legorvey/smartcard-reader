# Smart Card Reader

![Smart Card Reader hardware visualization](assets/smartcard-reader-hero.webp)

*AI-assisted visualization based on original hardware photographs; not an engineering drawing or operational evidence.*

A C++17 contactless smart card presence and ATR monitor for embedded Linux, built on PC/SC Lite and evaluated on a FriendlyARM NanoPi NEO with a HID Global OMNIKEY 5122 reader.

Developed as an embedded Linux engineering internship project at PT INTI. Version `v0.8` is the frozen proof-of-concept baseline; autonomous boot operation via `systemd` has not been deployed or verified.

## Scope

The application detects physical card presentations, extracts Answer to Reset (ATR / contactless pseudo-ATR) bytes from PC/SC status updates, compares them against optional sample profiles, suppresses duplicate logical events from short presence dropouts, and recovers from reader disconnects or `pcscd` restarts.

Event filtering tracks continuous logical card presence, not unique card identity. ATR equality is neither unique identification nor authentication. The software does not read balances, personal data, or transaction history, does not authenticate with a SAM, does not process payments, and does not write to cards.

## Hardware

- **SBC**: FriendlyARM NanoPi NEO (`armv7l`, Allwinner sun8i, ~495 MiB RAM, Buildroot 2025.02.19, kernel 6.6.161, glibc 2.40, PC/SC Lite 2.1.0)
- **Reader**: HID Global OMNIKEY 5122 (USB VID:PID `076b:5412`, contactless interface `5122CL`)

## Architecture

```mermaid
flowchart LR
    Card["Contactless Card"] <-->|"13.56 MHz RF\n(ISO/IEC 14443)"| Reader["HID OMNIKEY 5122\n076b:5412 (5122CL)"]
    Reader <-->|"USB CCID"| Host["NanoPi NEO\npcscd + ifd-ccid"]
    Host <-->|"PC/SC IPC\n(AF_UNIX)"| App["smartcard-reader\n(C++17)"]
```

PC/SC headers (`<winscard.h>`) and `libpcsclite` are isolated inside `src/pcsc_backend.cpp`. Debounce filtering, ATR formatting, and recovery logic compile and run under unit tests without hardware.

## Build and Test

Requirements (native): `g++` (C++17), `make`, `libpcsclite-dev`, `pkg-config`.
Optional ARMv7 cross-build: Buildroot or Arm GNU toolchain (`arm-none-linux-gnueabihf-g++`), target sysroot with `libpcsclite`, and `qemu-user`.

```bash
# Native build and hardware-free tests
make

# ARMv7 cross-compilation and QEMU verification
SDK=/path/to/arm-sdk make all-arm
```

On Windows PowerShell with WSL:

```powershell
.\scripts\build-wsl.ps1
.\scripts\build-wsl.ps1 -Arm -Sdk /path/to/arm-sdk
```

From a WSL `/mnt/*` mount, `scripts/build.sh` stages sources into a temporary Linux-native directory to preserve permissions and build speed. Setting `WSL_BUILD_DIR` enforces strict path and marker validation.

## Usage

```bash
./build-native/smartcard-reader-native --log-file run.log -v
```

Common flags: `--present-ms` (`500`), `--removal-ms` (`2000`), `--poll-ms` (`100`), `--retry-ms` (`1000`), `--reader-match` (`5122CL` or `auto`), `--log-file <path>`, `-v` / `--verbose`, `--debug`, `--version`, `--help`. See [docs/connectivity-and-deployment.md](docs/connectivity-and-deployment.md) for the complete flag table and remote deployment helper.

## Testing Evidence

### Automated Tests (Hardware-Free)

Executed by `make test` and GitHub Actions (`.github/workflows/ci.yml`, `ubuntu-latest`, `-Werror`):

- `test_card_filter`: `16/16` passed
- `test_monitor_recovery`: `9/9` passed
- `tests/test_cli_signals.sh`: `6/6` groups passed
- `tests/test_build_script.sh`: `7/7` passed
- `tests/test_summarize_log.py`: `2/2` passed

### Physical Hardware Evidence (NanoPi NEO)

Verified sanitized ARM `v0.8` verbose run (analyzed with `scripts/summarize-log.py`, summary parity confirmed; `508 ms` detection latency for both events, `9` suppressed bounces `264` to `281 ms`, reader and PC/SC recovery in `3.412 s`):

```text
Accepted presence events : 2
Events with ATR          : 2
Events without ATR       : 0
Mute events              : 0
Raw transitions          : 26
Suppressed bounces       : 9
Counter discontinuities  : 0
Reader disconnects       : 1
PC/SC interruptions      : 1
Recoveries               : 1
[OK] PC/SC context released
Remote session exited (code 0).
```

Earlier native runs verified `v0.5`–`v0.7` (`2/2` ATRs each) and a WSL2 4-scenario trial (`40/40` with ATR). Subsequent `v0.8` e-money runs recorded `21/21` ATRs (`INCONCLUSIVE`), `19/21` (`90.5%`, `19/19` ATRs), a stationary + sequential run (`11/11` ATRs, `14` dropouts suppressed, `0` duplicates), `20` events at `5.7` to `10.1 s` intervals (`20/20` ATRs, conditional on confirmed count), and a partial ~`10`-minute endurance run (`4/4` ATRs up to `646.308 s`, interrupted by Ethernet loss). See [docs/testing-and-results.md](docs/testing-and-results.md) and [docs/project-status.md](docs/project-status.md).

## Known Limitations

- Software debounce suppresses short dropouts (~264 to 282 ms observed), but does not prove the underlying RF instability is fixed.
- A continuous false `CARD_EMPTY` longer than `--removal-ms` cannot be distinguished from physical removal.
- Automated tests verify software logic only, not RF or electrical reliability.
- Cold-boot USB enumeration and unattended `systemd` boot operation remain unverified.

See [docs/known-limitations.md](docs/known-limitations.md) for the full list.

## Documentation

- [Project status and summary](docs/project-status.md) | [Architecture](docs/architecture.md) | [Hardware and platform](docs/hardware-and-platform.md) | [Development history](docs/development-history.md)
- [USB diagnostics](docs/usb-and-driver-diagnostics.md) | [Cross-compilation](docs/cross-compilation.md) | [Connectivity and deployment](docs/connectivity-and-deployment.md)
- [Filtering and ATR](docs/filtering-and-atr.md) | [Testing and results](docs/testing-and-results.md) | [Acceptance protocol](docs/acceptance-testing.md)
- [Known limitations](docs/known-limitations.md) | [References](docs/references.md) | [Deployment guide](deployment/deployment-guide.md) | [Changelog](CHANGELOG.md)

## Licensing

License selection for the original C++17 source code is pending confirmation before public release. This project dynamically links against `libpcsclite` (BSD-3-Clause); no SDK binaries or copyrighted research PDFs are redistributed.
