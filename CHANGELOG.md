# Changelog

## v0.8

Frozen proof-of-concept baseline (default thresholds `500 ms` present, `2000 ms` removal, `100 ms` poll).

### Fixed
- Settled prior candidate states whose debounce threshold elapsed before a non-ambiguous state transition arrived mid-poll (caught on NanoPi v0.7 when a `2027 ms` empty interval was logged as a bounce instead of `READY`).
- Suppressed PowerShell `Test-NetConnection` progress-bar overlay in `scripts/deploy-target.ps1` and excluded `bash -c` from `Inspect` process listings.

### Added
- Regression test `test_threshold_settled_before_poll_timeout` covering both empty-to-present and present-to-empty mid-poll boundaries plus ambiguous counter jumps (`test_card_filter` `16/16`).

## v0.7

### Added
- Native `--log-file <path>` option writing flushed output and session summary directly to disk.
- `SIGHUP` graceful-stop handling alongside `SIGINT` and `SIGTERM`, reporting the signal that stopped the process.
- `SCARD_STATE_UNPOWERED` tracking and explicit missing-ATR reasons (`MUTE`, `UNPOWERED`, or empty ATR) with hex state flags.
- `--reader-match auto` option to select a reader automatically when exactly one is enumerated.
- Expanded deterministic unit, recovery, and CLI signal test suites (`15/15` filter, `9/9` recovery, `6/6` CLI/signal groups).
- Parameterized PowerShell deployment helper (`scripts/deploy-target.ps1`) with safe `scp -O` log staging, input validation, and POSIX argument quoting.
- Staged `systemd` service hardening directives, `EnvironmentFile` support, and `[Unit]` start-limit placement.

### Fixed
- Preserved delayed-ATR tracking across short suppressed raw `CARD_EMPTY` bounces.
- Cleared cached ATR on PC/SC event-counter discontinuities to prevent stale ATR leakage.
- Bounded `SCardListReaders` multi-string buffer parsing with `strnlen` and double-NUL sentinel padding.
- Routed `SCARD_F_COMM_ERROR`, `SCARD_F_INTERNAL_ERROR`, `NeedReader` errors, and unexpected `SCARD_E_CANCELLED` results through context re-establishment.
- Rejected contradictory PC/SC card-state flags (both `PRESENT` and `EMPTY`, or neither).
- Added `errno == ERANGE` check in integer option parsing, fixed unknown trailing CLI option reporting, and guarded `DualLogger` write failures.
- Fixed trailing-backslash quote escaping on Windows `scp.exe -O` log retrieval and `tee` `SIGINT` truncation during SSH runs.
- Made default `make` build and test natively without requiring an ARM cross-toolchain.

## v0.6

- Refactored monolithic proof of concept into modular C++17 units isolating `<winscard.h>` to `src/pcsc_backend.cpp`.
- Added default concise output plus `--verbose` and `--debug` modes, configurable debounce thresholds, and capped exponential reconnect backoff.
- Added initial deterministic filter and recovery test suites.

## v0.5

- Added status-only ATR capture from `SCARD_READERSTATE.rgbAtr` and sample profile matching.
- Validated in controlled WSL2 trials (`40/40` accepted events with ATR) and native NanoPi execution (`2/2` accepted events with ATR).

## v0.4

- Added application-level debounce (`500 ms` present, `2000 ms` empty rearm) and 16-bit event-counter discontinuity reset.

## v0.3

- Tested persistent `SCardConnect` sessions; observed direct-contact dropouts and extra Polkit `access_card` authorization requirements.

## v0.2

- Added raw `SCardGetStatusChange` presence monitoring with monotonic timestamps and event counters.

## v0.1

- Initial PC/SC context establishment and reader interface enumeration.
