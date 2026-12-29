# Testing Methodology and Results

## Automated Hardware-Free Tests

Run with `make test` (included in default `make`). All automated suites execute without a smart card reader or `pcscd`.

| Suite | Count | What It Verifies |
|---|---|---|
| `tests/test_card_filter.cpp` | `16/16` pass | Normal present/remove with ATR profile matching; replay of 7 real ~280 ms false-removal dropouts; 120 s stationary hold; rapid taps (both below and above `--removal-ms`); startup with card present; 16-bit counter wraparound; counter discontinuities (`delta > 1`, `delta == 1 && !changed`, `delta == 0 && changed`); `MUTE`, missing, and delayed ATR; delayed ATR surviving a suppressed bounce; `UNPOWERED` propagation and clearing; stale-ATR clearing on discontinuity; contradictory flag rejection; short `PRESENT` bounce suppression; `resetForReconnect()` and ATR bounds (`0`, `1`, `33`, `34`); mid-poll threshold settlement before transition (`2027 ms` empty & `540 ms` present); zero-threshold edge case. |
| `tests/test_monitor_recovery.cpp` | `9/9` pass | Waiting for reader and selecting `5122CL`; disconnect and reconnect via `UNAVAILABLE` and `ReaderUnavailable`; `pcscd` outage recovery with capped exponential backoff; real `shouldStop()` polling during backoff; unexpected `SCARD_E_CANCELLED` recovery; `NeedReader` error re-establishing context; multi-reader wait and `auto` single-reader match; contradictory flags triggering rediscovery; `releaseContext()` error reporting. |
| `tests/test_cli_signals.sh` | `6/6` groups pass | Unwritable `--log-file` exits `2`; unknown trailing flag reports `Unknown option`; upper bound, non-numeric, overflow, empty `--reader-match`, and missing value exit `2`; graceful `SIGINT`, `SIGTERM`, and `SIGHUP` flush stop reason, summary, and clean shutdown line to both stdout and `--log-file` (readiness-polled, no fixed sleep race). |
| `tests/test_build_script.sh` | `7/7` pass | Rejects unsafe `WSL_BUILD_DIR` paths (project dir, child, parent, unmarked non-empty dir, `.git` dir, symlink) without touching files; accepts an empty directory, writes `.smartcard-reader-build-workspace`, and allows marked reuse. |
| `tests/test_summarize_log.py` | `2/2` pass | Log parsing, latency and bounce statistics, delayed ATR handling, and summary mismatch detection. |

## WSL2 Controlled Reliability Benchmark (v0.5)

Four controlled scenarios using one sample card per type and 10 intended physical presentations per scenario (40 planned taps total). Cards were placed after `[READY]`, held until accepted, then removed until `[READY]` returned.

| Scenario | Accepted / Planned | Events with ATR | Raw-to-Accepted Latency | Transient Gaps Suppressed |
|---|---|---|---|---|
| A: e-money, direct contact | `10 / 10` | `10 / 10` | min `506 ms`, median `506 ms`, mean `618 ms`, max `1626 ms` | `24` gaps across `8/10` taps (`78.337 s` total present window) |
| B: e-money, ~1 cm non-metal spacer | `10 / 10` | `10 / 10` | `506 ms` (`10/10`) | `1` gap (`1.768 s`, `59.615 s` total present window) |
| C: e-KTP, direct contact | `10 / 10` | `10 / 10` | `506 ms` (`10/10`) | `0` gaps (`86.883 s` total present window; longest hold `38.809 s`) |
| D: e-KTP, ~1 cm non-metal spacer | `10 / 10` | `10 / 10` | Not recorded per tap in checkpoint notes | Not recorded per tap in checkpoint notes |

Total: `40/40` accepted presence events, `40/40` events with ATR.

Caveats: single sample per card type, uncalibrated spacer thickness, variable hold durations, and no independent optical/mechanical ground truth. These trials validate functional behavior, not statistical production reliability.

## NanoPi NEO Native Execution Evidence

- **v0.5 native run**: Established PC/SC context, selected `5122CL`, accepted `2/2` e-money events with 13-byte ATR (`3B 88 80 01 4A 43 4F 50 42 4D 42 32 60`), and suppressed 7 transient ~264 to 280 ms dropouts during the second hold:
  1. `20.818s -> 21.098s` (`280 ms`)
  2. `21.426s -> 21.706s` (`280 ms`)
  3. `22.818s -> 23.098s` (`280 ms`)
  4. `23.634s -> 23.898s` (`264 ms`)
  5. `24.978s -> 25.258s` (`280 ms`)
  6. `25.538s -> 25.802s` (`264 ms`)
  7. `27.138s -> 27.418s` (`280 ms`)
  Raw-to-accepted latencies were `507 ms` (event 1) and `512 ms` (event 2).
- **v0.6 native run**: Retrieved log confirmed `2/2` accepted e-money events (`[22.203s]` and `[40.663s]`), both with the 13-byte ATR and profile match, separated by `[37.148s] [READY]`. Earlier missing console lines were traced to PowerShell `Test-NetConnection` progress-bar rendering. Process inspection confirmed no lingering daemon.
- **v0.7 native run**: Verified SHA256 on target, enumerated OMNIKEY 5122 (`076b:5412`) on Bus 005, accepted `2/2` e-money events with ATR, reported `0` counter discontinuities and `21` raw transitions, suppressed `8` bounces (`258`, `264`, `280`, `282 ms` plus one `2027 ms` mid-poll boundary case that motivated v0.8), exited `0` on a single `Ctrl+C` with `[INFO] Stop requested by SIGINT`, full `--- Session Summary ---`, and `[OK] PC/SC context released`. Log retrieval via `FetchLogs` succeeded cleanly.
- **v0.8 native run (verified from retrieved verbose log)**: Sanitized ARM `v0.8` binary (`smartcard-reader-arm`) ran on the NanoPi NEO and passed `scripts/summarize-log.py` with full summary parity (exit `0`):
  - Startup with card present triggered `[0.522s] [WAIT] Card already present; remove card to arm`.
  - Reader unavailability (`[1.029s]`) and PC/SC service interruption (`[2.033s]`) recovered at `[4.441s]` (`3.412 s` elapsed), followed by post-recovery `[5.200s] [WAIT]` disarmed safeguard and `[7.602s] [READY]`.
  - Accepted `2/2` e-money events (`[9.844s]` and `[28.116s]`), both with 13-byte ATR (`3B 88 80 01 4A 43 4F 50 42 4D 42 32 60`) and profile match, detection latency `508 ms` (`min=508, median=508.0, max=508 ms`), `0` counter discontinuities, `9` suppressed short `CARD_EMPTY` bounces (`min=264, median=280.0, max=281 ms`: 5 during hold 1, 4 during hold 2), `3` `[READY]` transitions, and clean `SIGINT` shutdown with `[OK] PC/SC context released`.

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

### Acceptance Run 1: Mandiri e-money (v0.8, INCONCLUSIVE)

Analyzed with `scripts/summarize-log.py` (exit `0`, full summary parity confirmed):

- **Functional execution**: `PASS` (`0` counter discontinuities, `0` reader disconnects, `0` PC/SC interruptions, clean `SIGINT` shutdown with `[OK] PC/SC context released`).
- **ATR availability for accepted events**: `21/21` (13-byte e-money ATR matching `Matches tested e-money ATR`; `0` missing, `0` delayed, `0` mute).
- **Timing and bounce filtering**: detection latency `min=507`, `median=508.0`, `mean=509.7`, `max=516 ms`; `21` suppressed bounces (`min=263`, `median=265.0`, `max=328 ms`); `85` raw transitions; `22` `[READY]` transitions.
- **Physical presentation accuracy**: `INCONCLUSIVE`. The intended physical count was `20`, but the operator could not reliably confirm the actual physical count. The extra accepted event is not classified as a confirmed duplicate, and no 100% physical detection success rate is claimed.
- **Controlled acceptance test**: requires repetition. Remaining acceptance experiments (`exp-02` through `exp-08`) remain pending.

### Acceptance Run 2: Mandiri e-money (v0.8, 19/21 Observed)

Analyzed with `scripts/summarize-log.py` (exit `0`, full summary parity confirmed):

- **Accepted-to-physical ratio**: `19/21` (`90.5%`, `21` operator-confirmed physical presentations, `19` accepted events).
- **ATR availability**: `19/19` (13-byte e-money ATR matching `Matches tested e-money ATR`; `0` missing, `0` delayed, `0` mute events accepted).
- **Timing and bounce filtering**: detection latency `min=507`, `median=510.0`, `mean=510.3`, `max=514 ms`; `51` raw transitions; `20` `[READY]` transitions; `6` suppressed bounces (four short `CARD_EMPTY` of `264` to `280 ms`, one short `CARD_PRESENT` of `373 ms`, and one `2 ms` `MUTE` `CARD_PRESENT`).
- **Session health**: `0` counter discontinuities, `0` reader disconnects, `0` PC/SC interruptions, clean `SIGINT` shutdown with `[OK] PC/SC context released`.
- **Interpretation note**: exact causes for the `2` missed logical events are not assumed without independent physical timing telemetry.

### Acceptance Run 3: Stationary Hold and Sequential Presentations (v0.8, Default Thresholds)

Analyzed with `scripts/summarize-log.py` (exit `0`, full summary parity confirmed):

- **Configuration**: default `v0.8` thresholds (`present=500 ms`, `removal=2000 ms`, `poll=100 ms`).
- **Log-observed events**: `11` accepted events (`1` stationary hold of `33.558 s` suppressing `14` short `CARD_EMPTY` dropouts of `259` to `280 ms` with `0` duplicate logical events, followed by `10` sequential accepted events spaced `6.3` to `9.5 s` apart).
- **ATR and timing**: `11/11` ATR availability (13-byte e-money ATR; `0` missing, `0` delayed, `0` mute); detection latency `min=507`, `median=507.0`, `mean=510.0`, `max=518 ms`; `27` total suppressed bounces (`259` to `360 ms`); `77` raw transitions; `12` `[READY]` transitions.
- **Session health**: `0` counter discontinuities, `0` reader disconnects, `0` PC/SC interruptions, clean `SIGINT` shutdown with `[OK] PC/SC context released`.
- **Ground-truth note**: operator-confirmed physical presentation count was not independently recorded for this run, so no physical-to-logical detection ratio is claimed.

### Acceptance Run 4: Realistic 5-10 s Intervals (v0.8, Default Thresholds)

Complete remote log analyzed with `scripts/summarize-log.py` (exit `0`, full summary parity confirmed; no missing lines in the retrieved log):

- **Accepted events and spacing**: `20` accepted events (`[18.745s]` to `[157.945s]`), inter-event spacing `5.72` to `10.14 s` (mean `7.33 s`).
- **ATR availability**: `20/20` (13-byte e-money ATR; `0` missing, `0` delayed, `0` mute).
- **Timing and bounce filtering**: detection latency `min=507`, `median=508.0`, `mean=510.1`, `max=520 ms`; `65` raw transitions; `21` `[READY]` transitions; `12` suppressed short `CARD_EMPTY` bounces (`262` to `280 ms`, `0` short `CARD_PRESENT` bounces).
- **Session health**: `0` counter discontinuities, `0` reader disconnects, `0` PC/SC interruptions, clean `SIGINT` shutdown with `[OK] PC/SC context released`.
- **Conditional accuracy note**: physical presentation accuracy remains conditional on the operator's independently confirmed physical tap count.

### Acceptance Run 5: Exploratory Short-Tap Boundary Test (v0.8, Default Thresholds)

Complete remote log analyzed with `scripts/summarize-log.py` (exit `0`, full summary parity confirmed). This is recorded as a **successful exploratory boundary test**, not a calibrated physical timing experiment: raw PC/SC state durations reflect middleware polling and reporting intervals, not precisely measured physical contact duration.

- **Group A (`5` fast physical presentations, ending at `24.999s`)**: `0/5` accepted events. Observed raw PC/SC `CARD_PRESENT` durations were `355`, `360`, `360`, `376`, and `1 ms` (the 5th reported raw `[MUTE]` with `flags=0x90222`).
- **Group B (`5` normal physical presentations, after `24.999s`)**: `5/5` accepted events with 13-byte e-money ATR (`0` missing, `0` delayed); detection latency `min=507`, `median=511.0`, `mean=510.6`, `max=516 ms`; `2` short `CARD_EMPTY` bounces suppressed (`279 ms` after Event 2, and `677 ms` during Event 5 removal where a transient `7 ms` raw `[MUTE]` occurred while disarmed at `[62.486s]`).
- **Raw `[MUTE]` vs. summary `Mute events`**: verbose `[MUTE]` lines log every `RawMuteChanged` transition reported by PC/SC (`SCARD_STATE_MUTE`). The session summary's `Mute events: 0` counts only accepted logical presence events that settle while `MUTE` (without ATR).
- **Session totals**: `25` raw transitions, `7` suppressed bounces, `6` `[READY]` transitions, `0` counter discontinuities, `0` reader disconnects, `0` PC/SC interruptions, clean `SIGINT` shutdown with `[OK] PC/SC context released`.

### Acceptance Run 6: Partial Endurance Run (v0.8, Interrupted by Ethernet Loss)

Session `run_20261229_105728.log` was interrupted when the wired Ethernet link disconnected and hardware access ended. Because Ethernet was unavailable, the remote log could not be retrieved or parsed with `scripts/summarize-log.py`.

- **Observed evidence prior to disconnect**: `4` accepted events with `4/4` ATR results, approximately `10` minutes of idle operation, and successful card detection after the idle period.
- **Last observed state**: `[READY]` at `646.308 s`.
- **Termination**: SSH exited with code `255`, and the Ethernet adapter subsequently reported `Disconnected`. This does not indicate an application crash.
- **Status and limitation**: partial endurance only. The full `60`-minute endurance test was not completed and remains untested.

### Threshold Responsiveness Trade-Off and Operational Strategy

With the default `--present-ms 500` and `--removal-ms 2000`, each full detect-and-rearm cycle takes roughly `2.5 s` (`~510 ms` detection plus `~2040 ms` removal settling). Under the intended conventional toll-gate assumption of approximately `5` to `10 s` between sequential vehicle presentations (an operational assumption, not a measured toll-gate specification), this cycle leaves margin against transient `CARD_EMPTY` dropouts (`258` to `287 ms` observed on the NanoPi NEO, and once `1.768 s` in an earlier WSL2 trial).

| Config | `--present-ms` | `--removal-ms` | Status |
|---|---|---|---|
| A | `500` | `2000` | `RECORDED_BASELINE` (default retained) |
| B | `500` | `1000` | `DEFERRED` |
| C | `500` | `750` | `DEFERRED` |
| D | `500` | `500` | `DEFERRED` |

Aggressive removal-threshold optimization is deferred; default `v0.8` thresholds remain unchanged to prioritize reliable logical presence events over maximum throughput.
