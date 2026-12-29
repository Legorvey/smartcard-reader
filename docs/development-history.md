# Development History and Failed Experiments

This document summarizes the engineering path from initial scoping through v0.8, including failed experiments that shaped later decisions.

## Scope Definition

The project initially surveyed broader automated toll-collection hardware concepts before narrowing to a read-only Linux C++ application on existing hardware: an HID Global OMNIKEY 5122 reader connected to a FriendlyARM NanoPi NEO running Buildroot Linux. Scope explicitly excluded Secure Access Module (SAM) authentication, balance reads, payment/debit transactions, and card writes.

## Version Progression

### v0.1: Enumeration
Established a PC/SC context (`SCardEstablishContext`), listed readers (`SCardListReaders`), and classified the OMNIKEY 5122's contactless (`5122CL`) and contact (`5122`) interfaces.

### v0.2: Raw Presence Monitor
Polled `SCardGetStatusChange` at 250 ms intervals with monotonic timestamps and upper-16-bit PC/SC event counters. Live tests exposed repeatable ~280 ms false `CARD_EMPTY` to `CARD_PRESENT` dropout gaps (mean 280.6 ms across five measured gaps: 282, 280, 280, 281, and 280 ms) while a contactless card stayed stationary, alongside an uninterrupted 117.688 s present dwell.

### v0.3: Persistent Session Experiment
Attempted `SCardConnect` (`SCARD_SHARE_SHARED`) and 30 s holds without APDUs. This triggered an additional Polkit `access_card` denial on WSL2 and still dropped out (`CARD_NOT_PRESENT`) under direct card contact (at 0.016 s, 7.741 s, 0.678 s, and 0.398 s in exploratory runs). Placing a ~1 cm non-metal spacer stabilized the 30 s hold. Conclusion: coupling distance affects RF stability, and raw presence still needs application-level debouncing rather than assuming a persistent session stays connected.

### v0.4: Debounced Event Monitor
Moved to 100 ms polling with status-only debouncing: 500 ms continuous `PRESENT` acceptance, 2000 ms continuous `EMPTY` rearm, startup-disarmed protection, and event-counter discontinuity resets. Initial test suppressed 8 transient gaps and produced 3 clean accepted events. Cross-compiled v0.1 through v0.4 for ARMv7 hard-float.

### v0.5: Status-Only ATR and Profile Matching
Added ATR capture directly from `SCARD_READERSTATE.rgbAtr` when `PRESENT` and not `MUTE` (`0 < cbAtr <= 33`), avoiding `SCardConnect` and extra Polkit rules. Matched observed 13-byte sample ATRs. Validated in four WSL2 trials (`40/40` accepted events with ATR) and first native NanoPi run (`2/2` accepted e-money events with ATR, 7 suppressed ~264 to 280 ms dropouts).

### v0.6: Modular Refactor and Recovery
Split the single-file POC into modular C++17 units isolating `<winscard.h>` to `src/pcsc_backend.cpp`. Added default concise output, `--verbose` and `--debug` modes, configurable CLI thresholds, explicit `MUTE` and delayed-ATR handling, wraparound-safe 16-bit counter math, automatic reader rediscovery, `pcscd` outage recovery with capped backoff, and deterministic unit/recovery tests.

### v0.7: Phase E Fixes and Hardening
Addressed issues caught during physical NanoPi testing and code review:
- Native `--log-file <path>` and `SIGHUP` handling paired with `exec` in deployment scripts (fixes SSH `Ctrl+C` truncation caused by `tee` dying on `SIGINT`).
- Staging fetched logs through a space-free temporary directory (fixes Windows `scp.exe -O` trailing-backslash quote escaping).
- Preserving delayed-ATR state across short suppressed bounces and clearing stale ATR on counter discontinuities.
- Adding `SCARD_STATE_UNPOWERED` tracking, bounded `SCardListReaders` parsing, `SCARD_F_COMM_ERROR`/`SCARD_F_INTERNAL_ERROR` recovery, unexpected `SCARD_E_CANCELLED` recovery, contradictory flag rejection, CLI validation hardening, and clean-clone safe `Makefile` defaults.

### v0.8: Mid-Poll Boundary Fix and Clean Script Output
Retrieved physical NanoPi logs from v0.6 and v0.7. Confirmed v0.6 actually emitted the ATR on event 1 (missing console lines were caused by PowerShell `Test-NetConnection` progress-bar rendering) and v0.7 cleanly logged `2/2` events with ATR, `SIGINT` summary, and `FetchLogs`. The v0.7 verbose log caught one boundary bug (`2027 ms` empty interval arriving mid-poll logged as a bounce), fixed in v0.8 by settling `tick()` prior to non-ambiguous state transitions.

## Notable Failed Experiments

| Experiment | Failure Mode | Lesson / Resolution |
|---|---|---|
| Legacy Debian 9 laptop (`libccid 1.4.26-1`) | `lsusb` saw `076b:5412`, but `pcsc_scan` hung waiting for a reader | Upstream `libccid 1.4.28` added OMNIKEY 5122 support; moved development to WSL2 Ubuntu with `libccid 1.7.1`. |
| Buildroot SDK host wrapper (`$SDK/bin/g++`, `qmake`) | `CPU ISA level is lower than required` | Wrapper ELF binaries required `x86-64-v4`, while the host CPU supported `x86-64-v3`. Invoked bundled external GCC 14.2.1 directly with `--sysroot`. |
| Default WSL2 Polkit policy | `SCardEstablishContext: Access denied` | WSL2 lacks an active console seat; added narrow account-scoped rule for `access_pcsc`. |
| Default OpenSSH `scp` to Buildroot target | `subsystem request failed on channel 0` | Target lacks an SFTP subsystem; switched to legacy `scp -O`. |
| Remote SSH `... \| tee run.log` on `Ctrl+C` | `tee` exited immediately on `SIGINT`, closing SSH before the app summary printed | Replaced with native `--log-file` and `exec`, plus `tee -i` fallback for older binaries. |
| `scp.exe -O ... "C:\path\to\my logs\"` | Trailing `\"` escaped the closing quote | Stage fetched logs in a space-free temp folder without trailing backslash, then copy via PowerShell. |
