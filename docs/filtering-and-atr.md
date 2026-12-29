# Event Filtering and ATR Handling

## Why Filtering Is Necessary

In raw `SCardGetStatusChange` testing with the OMNIKEY 5122, stationary contactless cards intermittently reported brief `CARD_EMPTY` followed by `CARD_PRESENT` transitions (typically ~264 to 282 ms, occasionally up to ~1.77 s) even while physically resting on the reader. Emitting raw PC/SC transitions directly produces duplicate logical events.

Application-level filtering separates raw middleware transitions from logical card-presence events while keeping raw diagnostics available under `-v` / `--verbose` and `--debug`.

## Debounce State Machine

Event filtering tracks continuous logical card presence, not unique card identity. It cannot detect whether a physical card was swapped for another card during an un-rearmed interval.

Default thresholds:

- `--present-ms`: `500` ms of continuous `CARD_PRESENT` before accepting an event.
- `--removal-ms`: `2000` ms of continuous `CARD_EMPTY` before rearming (`READY`).

Lifecycle rules:

1. **Startup disarmed**: A card already on the reader at startup or after reconnect emits `[WAIT] Card already present; remove card to arm` instead of a spurious presentation event.
2. **Rearm**: Continuous `CARD_EMPTY` for at least `--removal-ms` emits `[READY]` and sets `armed = true`.
3. **Accept**: Continuous `CARD_PRESENT` for at least `--present-ms` while `armed` emits `[EVENT N] CARD DETECTED`, clears `armed`, and attaches ATR and profile match (or an explicit missing-ATR warning).
4. **Suppressed bounce**: Any raw excursion that reverses before crossing its stability threshold increments `suppressedBounces` without altering logical state.
5. **Mid-poll threshold settlement**: On every non-ambiguous state transition, the filter runs `tick(sample.timestampMs)` before evaluating bounce detection so a state that stayed past its threshold settles cleanly even when the next transition arrives before `SCardGetStatusChange` times out.

## PC/SC Event-Counter Wraparound and Discontinuity

The upper 16 bits of `dwEventState` hold PC/SC's event counter. On every status report:

- `delta = static_cast<uint16_t>(counter - lastCounter)` handles `0xFFFF -> 0x0000` wraparound without false alarms.
- When `delta > 1`, `delta == 1 && !changed`, or `delta == 0 && changed`, the filter emits `CounterDiscontinuity`, disarms, resets `stableState` to `Unknown`, and clears `currentAtr_`, `currentMute_`, and `currentUnpowered_` so stale card data can never leak across a missed card swap.
- When forwarding `dwCurrentState` to `SCardGetStatusChange`, the monitor clears only `SCARD_STATE_CHANGED` while keeping the upper 16-bit counter intact, matching PC/SC semantics.
- Contradictory state reports (`PRESENT` and `EMPTY` both set, or neither set) are rejected and trigger reader rediscovery.

## ATR, `MUTE`, `UNPOWERED`, and Delayed ATR

- ATR bytes are captured directly from `SCARD_READERSTATE.rgbAtr` when `PRESENT`, not `MUTE`, and `1 <= cbAtr <= 33`.
- If a card is accepted while `MUTE`, `UNPOWERED`, or reporting empty ATR bytes, the application prints an explicit `[WARN]` with the reason and raw `flags=0x...` hex value, and keeps `acceptedAwaitingAtr_` set.
- `acceptedAwaitingAtr_` survives short suppressed `CARD_EMPTY` bounces (cleared only on `StableEmptyReady`, `CounterDiscontinuity`, reconnect reset, or once `DelayedAtrAvailable` is emitted).
- If a valid non-mute ATR arrives later during the same logical presentation, `[EVENT N] DELAYED ATR` is emitted once and summary counters move that event from `eventsWithoutAtr` to `eventsWithAtr`.
- Verbose `[MUTE]` lines record every raw `SCARD_STATE_MUTE` transition (`RawMuteChanged`). The session summary counter `Mute events` counts only accepted logical presence events that settle while `MUTE` (without ATR).

## Sample ATR Profiles

`src/atr_profile.cpp` contains two optional sample ATR strings observed during testing:

- `3B 88 80 01 4A 43 4F 50 42 4D 42 32 60` (matches tested e-money sample)
- `3B 88 80 01 57 69 4C 4C 20 21 06 29 19` (matches tested e-KTP sample)

These strings are card-product-class contactless pseudo-ATRs. ATR equality is neither unique card identification nor cryptographic authentication, and contains no personal data.
