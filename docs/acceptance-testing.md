# Physical Hardware Acceptance Testing Protocol

This protocol defines repeatable physical tests for the v0.8 baseline on the NanoPi NEO and HID Global OMNIKEY 5122 (`076b:5412`). Automated unit tests do not substitute for these runs.

Record results in copies of:

- `tests/acceptance/acceptance-template.csv`
- `tests/acceptance/acceptance-template.json`

Keep operator-confirmed physical presentations separate from application event counters so missed and duplicate events are visible.

## Test Setup

1. Run with `-v` (`--verbose`) so raw transitions, bounces, and detection latencies are captured.
2. Verify the target binary SHA256 before running (`-Action Deploy` and `-Action Verify`).
3. Validate the sanitized publication ARM build (`smartcard-reader-arm`) separately from any internal build because they are distinct artifacts compiled with separate binary labels.
4. Keep raw logs containing hardware serial numbers local; publish only summarized or redacted results.

## Operational Context and Scope Boundaries

The intended operational context is a conventional toll gate with sequential vehicle servicing. Testing assumes approximately `5` to `10` seconds between consecutive vehicle presentations. This figure is an operational assumption, not a measured toll-gate performance specification.

The `v0.8` defaults (`--present-ms 500`, `--removal-ms 2000`, `--poll-ms 100`) are preserved to prioritize reliable logical card-presence events and duplicate suppression over maximum scanning throughput. Aggressive removal-threshold optimization (`1000`, `750`, `500 ms`) is deferred.

This protocol distinguishes four separate layers:

1. **Physical card presence detection**: raw PC/SC reader presence and empty transitions.
2. **ATR availability**: contactless pseudo-ATR bytes reported in `SCARD_READERSTATE.rgbAtr`.
3. **Application-level event filtering**: debounce settling, bounce suppression, and rearming.
4. **Actual financial transactions** (out of scope): this software does not perform unique card identification, balance retrieval, payment processing, debit operations, or cryptographic authentication.

## Experiment Suite

| ID | Priority | Procedure | Expected Outcome |
|---|---|---|---|
| `exp-01-realistic-intervals` | 1 | Start empty, wait for `[READY]`. Perform 20 independently counted presentations spaced approximately `5` to `10 s` apart using default `500/2000 ms` thresholds (hold >= `1 s` per tap). | 20 accepted events, 20 ATRs, 0 missed, 0 duplicates. |
| `exp-02-short-tap-boundary` | 2 | Test deliberate short presentations below `500 ms` alongside >= `500 ms` holds to observe missed-detection behavior at the presence threshold. | Sub-`500 ms` taps are suppressed as short `PRESENT` bounces; >= `500 ms` holds are accepted. |
| `exp-03-stationary-suppression` | 3 | Perform 5 holds of `60 s` each (remove and wait for `[READY]` between holds). Record bounce counts per hold. | 5 accepted events total, 0 duplicate events. Any false empty >= `2000 ms` is a documented failure mode. |
| `exp-04-multi-card-products` | 4 | Repeat controlled presentations across multiple e-money card products or issuers where available (beyond the initial single e-money and e-KTP samples). | Consistent presence detection and ATR capture per sample, without claiming unique card ID. |
| `exp-05-extended-continuous` | 5 | Run continuously over an extended idle and periodic-tap window. | Stable context, no memory/process hang, 0 spurious idle events. |
| `exp-06-disconnect-recovery` | 6 | While running `-v`, unplug the OMNIKEY USB connector for ~`5 s`, replug, wait for recovery and `[READY]`, tap card once. Repeat 3 times. | 3 disconnects, 3 recoveries, 3 clean post-recovery detections with ATR. |
| `exp-07-autonomous-readiness` | 7 | Verify graceful `SIGINT` shutdown (exit `0`, summary parity) and remote log SHA256 parity via `-Action FetchLogs`; boot-time `systemd` checks remain pending deployment approval. | Clean exit, matching log digests; unattended boot remains pending until approved and tested. |

## Analyzing Retrieved Logs

Run the stdlib-only analyzer on each retrieved log:

```bash
python3 scripts/summarize-log.py path/to/run_YYYYMMDD_HHMMSS.log
python3 scripts/summarize-log.py --json path/to/run_YYYYMMDD_HHMMSS.log
```

The script exits non-zero if parsed event counts disagree with the log's `--- Session Summary ---`.

## Endurance Test Procedure (30-60 Minutes)

Run default `v0.8` thresholds (`present=500 ms`, `removal=2000 ms`, `poll=100 ms`) continuously for `30` to `60` minutes with `-v` and `--log-file`:

1. **Initial check (`t = 0 min`)**: start with the reader empty, wait for `[READY]`, perform `2` controlled presentations (>= `1 s` hold, ~`5` to `10 s` apart), and record confirmed count.
2. **Idle windows**: leave the reader empty for `10`-minute intervals between checkpoints (`0` spurious events, `0` unexpected bounces, `0` disconnects expected).
3. **Periodic checkpoints (`t = 10, 20, 30 min`, and optionally `40, 50, 60 min`)**: perform `2` controlled presentations per checkpoint with independent manual counting.
4. **Stop and verify**: stop with a single `Ctrl+C`, confirm clean `SIGINT` shutdown and summary parity, retrieve the remote log via `-Action FetchLogs`, and verify with `scripts/summarize-log.py`.

Expected outcome for a `30`-minute run (`4` checkpoints): `8` accepted events matching `8` confirmed presentations, `8/8` ATRs, `0` spurious idle events, `0` discontinuities, `0` disconnects, and clean shutdown. For a `60`-minute run (`7` checkpoints): `14` accepted events matching `14` confirmed presentations.

## Disconnected-SSH Validation Procedure (External 5V/2A Power)

This procedure validates operation while the target SBC is powered independently by a DC `5V/2A` adapter and physically disconnected from the laptop. It tests a temporary `systemd-run` transient unit only; it does not install or enable a persistent boot service, and it does not validate cold-boot automatic startup.

1. **Power transition**: gracefully shut down the target (`poweroff`) before changing power. Disconnect laptop USB power so only one verified `5V/2A` supply feeds the board at any time. Confirm the OMNIKEY 5122 USB host connection and Ethernet link, then apply `5V/2A` power and wait for boot.
2. **Re-deploy after reboot**: because `/tmp` is volatile tmpfs, deploy and verify `smartcard-reader-arm` again into `/tmp/smartcard-reader-test/`.
3. **Check `systemd-run`**: confirm availability via `command -v systemd-run && systemd-run --version`.
4. **Launch transient unit**:
   ```bash
   systemd-run --unit=smartcard-reader-temp \
     --property=WorkingDirectory=/tmp/smartcard-reader-test \
     --property=KillSignal=SIGINT \
     /tmp/smartcard-reader-test/smartcard-reader-arm \
     -v --log-file /tmp/smartcard-reader-test/run_autonomous_v08.log
   ```
   Verify `systemctl status smartcard-reader-temp` reports `active (running)` and the log reaches `[READY]`, then exit SSH.
5. **Disconnected card test**: physically unplug the Ethernet cable from the laptop. Perform independently counted physical card presentations (e.g., `10` holds of >= `1 s`, spaced `5` to `10 s` apart).
6. **Reconnect, stop, and clean up**: reconnect Ethernet, stop cleanly with `systemctl stop smartcard-reader-temp`, clear any transient state with `systemctl reset-failed smartcard-reader-temp 2>/dev/null || true`, retrieve `run_autonomous_v08.log` via legacy `scp -O`, and verify summary parity using `scripts/summarize-log.py`.

Persistent automatic startup and cold-boot service acceptance require separate approval.
