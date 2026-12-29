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

## Experiment Suite

| ID | Procedure | Expected Outcome |
|---|---|---|
| `exp-01-emoney-20` | Start empty, wait for `[READY]`. Tap e-money card, hold until `[EVENT N]` + ATR, remove and wait for `[READY]`. Repeat 20 times. | 20 accepted events, 20 ATRs, 0 missed, 0 duplicates. |
| `exp-02-ektp-20` | Same procedure using e-KTP sample. Repeat 20 times. | 20 accepted events, 20 ATRs, 0 missed, 0 duplicates. |
| `exp-03-stationary-60s-x5` | Perform 5 holds of 60 s each (remove and wait for `[READY]` between holds). Record bounce counts per hold. | 5 accepted events total, 0 duplicate events. Any false empty >= 2000 ms is a documented failure mode. |
| `exp-04-rapid-intervals` | After Event 1, remove and re-present using measured gaps: `500`, `1000`, `1500`, `2000`, and `2500 ms` (with default `--removal-ms 2000`). | Gaps below `2000 ms` stay disarmed (1 logical event); gaps >= `2000 ms` settle `[READY]` and accept a new event. |
| `exp-05-idle-15min` | Leave reader empty for 15 minutes continuously. | 0 accepted events, 0 bounces, 0 disconnects. |
| `exp-06-usb-replug-x3` | While running `-v`, unplug the OMNIKEY USB connector for ~5 s, replug, wait for recovery and `[READY]`, tap card once. Repeat 3 times. | 3 disconnects, 3 recoveries, 3 clean post-recovery detections with ATR. |
| `exp-07-graceful-shutdown` | Press `Ctrl+C` once at the end of a run. | Exit code `0`, `[INFO] Stop requested by SIGINT`, complete `--- Session Summary ---`, `[OK] PC/SC context released`. |
| `exp-08-log-retrieval` | Retrieve remote logs via `-Action FetchLogs` and compare remote vs. local SHA256. | Identical byte count and SHA256 digest. |

## Analyzing Retrieved Logs

Run the stdlib-only analyzer on each retrieved log:

```bash
python3 scripts/summarize-log.py path/to/run_YYYYMMDD_HHMMSS.log
python3 scripts/summarize-log.py --json path/to/run_YYYYMMDD_HHMMSS.log
```

The script exits non-zero if parsed event counts disagree with the log's `--- Session Summary ---`.
