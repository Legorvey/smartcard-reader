#!/usr/bin/env python3
"""Parse Smart Card Reader Monitor logs (v0.6-v0.8) into structured acceptance metrics."""

from __future__ import annotations

import argparse
import json
import re
import statistics
import sys
from pathlib import Path
from typing import Any

TIME_RE = re.compile(r"^\[(?P<ts>\d+\.\d+)s\]\s+(?P<rest>.*)$")
RAW_RE = re.compile(r"^\[RAW\]\s+(?P<state>CARD_PRESENT|CARD_EMPTY)\b")
BOUNCE_RE = re.compile(r"^\[BOUNCE\]\s+Suppressed short (?:PRESENT|EMPTY)\s+\((?P<ms>\d+)\s+ms\)")
EVENT_RE = re.compile(r"^\[EVENT\s+(?P<num>\d+)\]\s+(?P<kind>CARD DETECTED|DELAYED ATR)")
ATR_RE = re.compile(r"^\[INFO\]\s+ATR\s+\((?P<len>\d+)\s+bytes\):\s+(?P<hex>.+)$")
PROFILE_RE = re.compile(r"^\[PROFILE\]\s+(?P<name>.+)$")
SUMMARY_KV_RE = re.compile(r"^(?P<key>[A-Za-z0-9/ ]+?)\s*:\s*(?P<val>\d+)\s*$")
STOP_RE = re.compile(r"\[INFO\]\s+Stop requested by\s+(?P<sig>[A-Z]+)")

SUMMARY_KEY_MAP = {
    "Accepted presence events": "accepted_events",
    "Events with ATR": "events_with_atr",
    "Events without ATR": "events_without_atr",
    "Mute events": "mute_events",
    "Raw transitions": "raw_transitions",
    "Suppressed bounces": "suppressed_bounces",
    "Counter discontinuities": "counter_discontinuities",
    "Reader disconnects": "reader_disconnects",
    "PC/SC interruptions": "pcsc_interruptions",
    "Recoveries": "recoveries",
}


def stats_summary(values: list[int | float]) -> dict[str, Any]:
    if not values:
        return {"count": 0, "min": None, "median": None, "mean": None, "max": None}
    return {
        "count": len(values),
        "min": round(min(values), 1),
        "median": round(float(statistics.median(values)), 1),
        "mean": round(float(statistics.mean(values)), 1),
        "max": round(max(values), 1),
    }


def parse_log_text(text: str) -> dict[str, Any]:
    lines = text.splitlines()
    version = None
    mode = None
    if lines:
        version = lines[0].strip()

    accepted_events = 0
    delayed_atr_events = 0
    raw_transitions = 0
    ready_events = 0
    counter_discontinuities = 0
    reader_disconnects = 0
    pcsc_interruptions = 0
    recoveries = 0
    mute_warnings = 0
    unpowered_warnings = 0
    empty_atr_warnings = 0
    bounce_durations_ms: list[int] = []
    latencies_ms: list[int] = []
    profile_counts: dict[str, int] = {}
    atr_event_numbers: set[int] = set()

    last_raw_present_ms: float | None = None
    current_event_num: int | None = None
    stop_signal: str | None = None
    clean_shutdown = False
    in_summary = False
    summary_section: dict[str, int] = {}

    for line in lines:
        if "mode=verbose" in line:
            mode = "verbose"
        elif "mode=debug" in line:
            mode = "debug"
        elif "mode=default" in line:
            mode = "default"

        if "--- Session Summary ---" in line:
            in_summary = True
            continue

        if in_summary:
            m_kv = SUMMARY_KV_RE.match(line.strip())
            if m_kv:
                mapped = SUMMARY_KEY_MAP.get(m_kv.group("key").strip())
                if mapped:
                    summary_section[mapped] = int(m_kv.group("val"))
                continue
            if "[OK] PC/SC context released" in line or "[OK] Clean shutdown" in line:
                clean_shutdown = True
            continue

        m_stop = STOP_RE.search(line)
        if m_stop:
            stop_signal = m_stop.group("sig")
            continue

        if "[OK] PC/SC context released" in line or "[OK] Clean shutdown" in line:
            clean_shutdown = True
            continue

        m_time = TIME_RE.match(line)
        if not m_time:
            continue

        ts_ms = float(m_time.group("ts")) * 1000.0
        rest = m_time.group("rest")

        m_raw = RAW_RE.match(rest)
        if m_raw:
            raw_transitions += 1
            if m_raw.group("state") == "CARD_PRESENT":
                last_raw_present_ms = ts_ms
            continue

        m_bounce = BOUNCE_RE.match(rest)
        if m_bounce:
            bounce_durations_ms.append(int(m_bounce.group("ms")))
            continue

        if rest.startswith("[AMBIGUOUS]"):
            counter_discontinuities += 1
            continue

        if rest.startswith("[READY]"):
            ready_events += 1
            current_event_num = None
            last_raw_present_ms = None
            continue

        m_ev = EVENT_RE.match(rest)
        if m_ev:
            ev_num = int(m_ev.group("num"))
            current_event_num = ev_num
            if m_ev.group("kind") == "CARD DETECTED":
                accepted_events += 1
                if last_raw_present_ms is not None and ts_ms >= last_raw_present_ms:
                    latencies_ms.append(round(ts_ms - last_raw_present_ms))
                    last_raw_present_ms = None
            else:
                delayed_atr_events += 1
            continue

        m_atr = ATR_RE.match(rest)
        if m_atr and current_event_num is not None:
            atr_event_numbers.add(current_event_num)
            continue

        m_prof = PROFILE_RE.match(rest)
        if m_prof:
            name = m_prof.group("name").strip()
            profile_counts[name] = profile_counts.get(name, 0) + 1
            continue

        if "[WARN] Reader unavailable" in rest:
            reader_disconnects += 1
        elif "[WARN] PC/SC service interrupted" in rest:
            pcsc_interruptions += 1
        elif "[OK] Recovered contactless reader" in rest:
            recoveries += 1
        elif "[WARN] ATR unavailable" in rest:
            if "MUTE" in rest:
                mute_warnings += 1
            elif "UNPOWERED" in rest:
                unpowered_warnings += 1
            else:
                empty_atr_warnings += 1

    events_with_atr = len(atr_event_numbers)
    events_without_atr = max(0, accepted_events - events_with_atr)

    mismatches: dict[str, dict[str, int]] = {}
    parsed_for_check = {
        "accepted_events": accepted_events,
        "events_with_atr": events_with_atr,
        "events_without_atr": events_without_atr,
        "suppressed_bounces": len(bounce_durations_ms),
        "counter_discontinuities": counter_discontinuities,
        "reader_disconnects": reader_disconnects,
        "pcsc_interruptions": pcsc_interruptions,
        "recoveries": recoveries,
    }
    if mode in ("verbose", "debug"):
        parsed_for_check["raw_transitions"] = raw_transitions

    if summary_section:
        for key, parsed_val in parsed_for_check.items():
            if key in summary_section and summary_section[key] != parsed_val:
                mismatches[key] = {"parsed": parsed_val, "summary": summary_section[key]}

    return {
        "version": version,
        "mode": mode,
        "accepted_events": accepted_events,
        "events_with_atr": events_with_atr,
        "events_without_atr": events_without_atr,
        "delayed_atr_events": delayed_atr_events,
        "mute_warnings": mute_warnings,
        "unpowered_warnings": unpowered_warnings,
        "empty_atr_warnings": empty_atr_warnings,
        "ready_events": ready_events,
        "raw_transitions": raw_transitions,
        "suppressed_bounces": stats_summary(bounce_durations_ms),
        "detection_latency_ms": stats_summary(latencies_ms),
        "counter_discontinuities": counter_discontinuities,
        "reader_disconnects": reader_disconnects,
        "pcsc_interruptions": pcsc_interruptions,
        "recoveries": recoveries,
        "profile_counts": profile_counts,
        "stop_signal": stop_signal,
        "clean_shutdown": clean_shutdown,
        "summary_present": bool(summary_section),
        "summary_section": summary_section,
        "summary_mismatches": mismatches,
    }


def format_text(report: dict[str, Any], path: Path) -> str:
    b = report["suppressed_bounces"]
    l = report["detection_latency_ms"]
    lines = [
        f"Log file               : {path}",
        f"Version                : {report['version'] or 'unknown'}",
        f"Mode                   : {report['mode'] or 'unknown'}",
        f"Accepted events        : {report['accepted_events']}",
        f"Events with ATR        : {report['events_with_atr']}",
        f"Events without ATR     : {report['events_without_atr']}",
        f"Delayed ATR events     : {report['delayed_atr_events']}",
        f"READY transitions      : {report['ready_events']}",
        f"Raw transitions        : {report['raw_transitions']}",
        f"Suppressed bounces     : {b['count']} (min={b['min']}, median={b['median']}, max={b['max']} ms)",
        f"Detection latency (ms) : count={l['count']} min={l['min']} median={l['median']} mean={l['mean']} max={l['max']}",
        f"Counter discontinuities: {report['counter_discontinuities']}",
        f"Reader disconnects     : {report['reader_disconnects']}",
        f"PC/SC interruptions    : {report['pcsc_interruptions']}",
        f"Recoveries             : {report['recoveries']}",
        f"Profiles               : {report['profile_counts']}",
        f"Stop signal            : {report['stop_signal'] or 'none'}",
        f"Summary present        : {report['summary_present']}",
        f"Clean shutdown         : {report['clean_shutdown']}",
    ]
    if report["summary_mismatches"]:
        lines.append(f"Summary mismatches     : {report['summary_mismatches']}")
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description="Summarize Smart Card Reader Monitor logs.")
    parser.add_argument("log_file", type=Path, help="Path to log file produced by the monitor")
    parser.add_argument("--json", action="store_true", help="Output JSON instead of text")
    args = parser.parse_args()

    if not args.log_file.is_file():
        print(f"[ERROR] Log file not found: {args.log_file}", file=sys.stderr)
        return 2

    text = args.log_file.read_text(encoding="utf-8", errors="replace")
    report = parse_log_text(text)

    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print(format_text(report, args.log_file))

    return 1 if report["summary_mismatches"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
