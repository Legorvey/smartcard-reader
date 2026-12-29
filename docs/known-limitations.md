# Known Limitations

- **Detection is not payment processing**: This application does not read balances, personal records, or transactions, does not perform debit operations, does not talk to a SAM, and does not write to cards.
- **ATR matching is not identification or authentication**: Two cards of the same product family share the same contactless pseudo-ATR. Matching an ATR cannot uniquely identify a card or prove authenticity.
- **Presence tracking, not identity tracking**: Event filtering tracks continuous logical card presence, not unique card identity. Swapping cards inside an un-rearmed interval cannot be distinguished from a single held card.
- **Root cause of raw RF dropouts is unproven**: Transient `CARD_EMPTY` / `CARD_PRESENT` transitions (~264 to 282 ms, occasionally up to ~1.77 s) occurred on both WSL2 and NanoPi NEO during stationary holds. Application debouncing suppresses duplicate logical events, but does not prove whether RF coupling, card placement, reader firmware, or USB power causes the underlying instability.
- **False absence vs. real removal**: Software cannot distinguish a physical card removal from a continuous false `CARD_EMPTY` report lasting longer than `--removal-ms`.
- **Rapid consecutive taps**: Two legitimate taps separated by less than `--removal-ms` (default `2000 ms`) are treated as a single continuous presentation until the reader stays empty long enough to rearm.
- **Sample coverage**: Hardware trials used a single sample of each tested card type (one e-money card and one e-KTP). Behavior across other card models or issuers is untested.
- **Automated tests do not certify hardware**: Unit, recovery, and signal tests use an in-memory fake PC/SC backend and cannot catch RF, USB electrical, or target OS issues.
- **USB cold-boot reliability is unverified**: Earlier NanoPi USB host enumeration failures (`error -71`) resolved in subsequent bench runs without isolating the exact root cause. Cold-boot and repeated-boot reliability remain untested.
- **Extended endurance is partially validated**: A continuous run operated through approximately 10 minutes of idle time and post-idle detection (last `READY` at `646.308 s`) before Ethernet link loss interrupted SSH; a full 30 to 60 minute endurance test remains uncompleted.
- **Unattended operation is unverified**: `systemd` deployment templates are staged in `deployment/`, but autonomous boot operation without an active SSH session has not yet been tested on target hardware.
