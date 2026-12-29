#!/usr/bin/env python3
"""Unit tests for scripts/summarize-log.py."""

import importlib.util
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "scripts" / "summarize-log.py"

spec = importlib.util.spec_from_file_location("summarize_log", SCRIPT)
assert spec is not None and spec.loader is not None
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)


SAMPLE_VERBOSE = """Smart Card Reader Monitor v0.8 - Card Information Monitor
Thresholds: present=500ms removal=2000ms poll=100ms retry=1000ms reader=5122CL mode=verbose
Press Ctrl+C or send SIGTERM/SIGHUP to stop

[0.500s] [OK] PC/SC context established
[0.501s] [OK] Contactless reader selected: Reader 5122CL 00 00
[0.502s] [RAW] CARD_EMPTY (counter=0, delta=0, flags=0x12)
[2.502s] [READY] Remove-settled; ready for next card
[3.000s] [RAW] CARD_PRESENT (counter=1, delta=1, flags=0x10022)
[3.506s] [EVENT 1] CARD DETECTED
[3.506s] [INFO] ATR (13 bytes): 3B 88 80 01 4A 43 4F 50 42 4D 42 32 60
[3.506s] [PROFILE] Matches tested e-money ATR
[4.000s] [RAW] CARD_EMPTY (counter=2, delta=1, flags=0x20012)
[4.280s] [BOUNCE] Suppressed short EMPTY (280 ms)
[4.280s] [RAW] CARD_PRESENT (counter=3, delta=1, flags=0x30022)
[5.000s] [RAW] CARD_EMPTY (counter=4, delta=1, flags=0x40012)
[7.000s] [READY] Remove-settled; ready for next card
[8.000s] [WARN] Reader unavailable (state flags 0x8); rediscovering
[9.000s] [OK] Recovered contactless reader: Reader 5122CL 00 00
[9.001s] [RAW] CARD_EMPTY (counter=0, delta=0, flags=0x12)
[11.001s] [READY] Remove-settled; ready for next card
[12.000s] [RAW] CARD_PRESENT (counter=1, delta=1, flags=0x10222)
[12.510s] [EVENT 2] CARD DETECTED
[12.510s] [WARN] ATR unavailable (card reported MUTE; flags=0x10222)
[12.800s] [EVENT 2] DELAYED ATR
[12.800s] [INFO] ATR (13 bytes): 3B 88 80 01 57 69 4C 4C 20 21 06 29 19
[12.800s] [PROFILE] Matches tested e-KTP ATR
[INFO] Stop requested by SIGINT

--- Session Summary ---
Accepted presence events : 2
Events with ATR          : 2
Events without ATR       : 0
Mute events              : 1
Raw transitions          : 7
Suppressed bounces       : 1
Counter discontinuities  : 0
Reader disconnects       : 1
PC/SC interruptions      : 0
Recoveries               : 1
[OK] PC/SC context released
"""

SAMPLE_DEFAULT = """Smart Card Reader Monitor v0.8 - Card Information Monitor
Thresholds: present=500ms removal=2000ms poll=100ms retry=1000ms reader=5122CL mode=default
Press Ctrl+C or send SIGTERM/SIGHUP to stop

[2.500s] [READY] Remove-settled; ready for next card
[10.000s] [EVENT 1] CARD DETECTED
[10.000s] [INFO] ATR (13 bytes): 3B 88 80 01 4A 43 4F 50 42 4D 42 32 60
[10.000s] [PROFILE] Matches tested e-money ATR
[14.000s] [READY] Remove-settled; ready for next card
"""


def main() -> int:
    r = mod.parse_log_text(SAMPLE_VERBOSE)
    assert r["mode"] == "verbose", r
    assert r["accepted_events"] == 2, r
    assert r["events_with_atr"] == 2, r
    assert r["events_without_atr"] == 0, r
    assert r["delayed_atr_events"] == 1, r
    assert r["mute_warnings"] == 1, r
    assert r["raw_transitions"] == 7, r
    assert r["suppressed_bounces"]["count"] == 1, r
    assert r["suppressed_bounces"]["max"] == 280, r
    assert r["detection_latency_ms"]["min"] == 506, r
    assert r["detection_latency_ms"]["max"] == 510, r
    assert r["reader_disconnects"] == 1, r
    assert r["recoveries"] == 1, r
    assert r["stop_signal"] == "SIGINT", r
    assert r["clean_shutdown"] is True, r
    assert r["summary_present"] is True, r
    assert r["summary_mismatches"] == {}, r

    d = mod.parse_log_text(SAMPLE_DEFAULT)
    assert d["mode"] == "default", d
    assert d["accepted_events"] == 1, d
    assert d["events_with_atr"] == 1, d
    assert d["detection_latency_ms"]["count"] == 0, d
    assert d["summary_present"] is False, d
    assert d["clean_shutdown"] is False, d

    print("summarize-log unit tests: 2/2 passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
