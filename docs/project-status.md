# Project Status and Summary

**Baseline:** `v0.8` (frozen proof-of-concept baseline, default thresholds `present=500 ms`, `removal=2000 ms`, `poll=100 ms`).

The hardware development and acceptance-testing phase is concluded. The project met its core objective: native ARMv7 C++17 execution on a FriendlyARM NanoPi NEO integrated with a HID Global OMNIKEY 5122 reader (`076b:5412`, contactless `5122CL`), producing filtered logical card-presence events and ATR output over SSH.

## Capability Classification

| Category | Capabilities |
|---|---|
| **Validated** | Native ARMv7 C++17 execution on NanoPi NEO; OMNIKEY 5122 contactless discovery (`5122CL` and `auto`); contactless card detection and status-only ATR capture (single Mandiri e-money and e-KTP samples); debounce filtering and short-dropout suppression; 16-bit PC/SC event-counter wraparound and discontinuity reset; live reader and `pcscd` recovery (`3.412 s` observed on target); clean `SIGINT`/`SIGTERM`/`SIGHUP` shutdown and `--log-file` flushing; `40` hardware-free automated checks (`16/16` filter, `9/9` recovery, `6/6` CLI/signals, `7/7` build script, `2/2` log analyzer) and GitHub Actions CI. |
| **Partially Validated** | Extended endurance (`~10 min` idle + `4/4` ATRs up to `646.308 s`, interrupted by Ethernet link loss, SSH exit `255`); physical acceptance trials (`19/21` rapid-tap trial; `20` events / `20/20` ATRs at `5.7` to `10.1 s` intervals with physical accuracy conditional on confirmed count; `33.6 s` stationary hold suppressing `14` dropouts with `0` duplicates; exploratory short-tap boundary `0/5` fast vs. `5/5` normal). |
| **Untested** | Full `30` to `60` minute continuous endurance run; broader card/issuer population beyond one sample each of Mandiri e-money and e-KTP; repeated 3-cycle USB unplug/replug acceptance run; cold-boot and repeated-boot USB enumeration reliability; unattended `systemd` boot operation without SSH. |
| **Out of Scope** | Unique card identification, cryptographic authentication, SAM integration, balance retrieval, payment or debit processing, and writing to smart cards. |

## Mentor-Facing Technical Summary

During the PT INTI internship, this project progressed from initial USB CCID/PC/SC feasibility checks through a modular C++17 monitoring application (`v0.1` to `v0.8`) cross-compiled for the NanoPi NEO ARMv7 Buildroot environment.

- **Architecture**: Hardware-dependent PC/SC Lite calls (`<winscard.h>`) are isolated behind `IPcscBackend` in `src/pcsc_backend.cpp`. Debounce filtering, ATR matching, and reconnect recovery run deterministically under unit tests without hardware.
- **Key findings**: Both WSL2 and NanoPi NEO exhibited brief false `CARD_EMPTY` transitions (typically `258` to `287 ms`, once `1.768 s` in WSL2) during stationary holds. Default `500 ms` presence and `2000 ms` removal thresholds suppress these transient dropouts while preserving practical margins for sequential `5` to `10 s` vehicle servicing (operational assumption).
- **Evidence**: All `40` automated checks pass locally and in CI. Native ARM `v0.8` runs verified card detection, ATR extraction, `507` to `520 ms` detection latency, live reader/PC/SC recovery (`3.412 s`), and clean `SIGINT` exit.
- **Boundaries**: Event filtering tracks continuous logical card presence, not unique card identity. ATR matching is not authentication or identification. Raw logs containing hardware serial numbers, SDK archives, and internal documents remain excluded from the public repository.

## Remaining Optional Work (Not Implemented)

- Complete a full `30` to `60` minute continuous endurance run when hardware access is available.
- Test additional e-money card products and issuers, plus a 3-cycle USB unplug/replug check.
- Request approval for persistent `systemd` deployment and verify cold-boot and unattended operation.
- Confirm licensing before adding a `LICENSE` file.
- Add operator-captured hardware photographs and terminal recordings under `assets/`.
