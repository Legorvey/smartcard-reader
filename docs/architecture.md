# Architecture and Design Decisions

## System Components

The application keeps hardware access behind a narrow interface so filtering and recovery logic can be tested deterministically without a reader or `pcscd`.

| File | Responsibility | External Dependencies |
|---|---|---|
| `src/atr_profile.{hpp,cpp}` | ATR length validation, uppercase hex formatting, sample profile matching | Standard library only |
| `src/card_filter.{hpp,cpp}` | Debounce state machine, bounce counting, 16-bit counter wraparound/discontinuity detection, mute/unpowered/delayed ATR tracking | Standard library only |
| `src/pcsc_interface.hpp` | Protocol-neutral flag bitmasks, result enum, `IPcscBackend` interface | Standard library only |
| `src/pcsc_backend.cpp` | `RealPcscBackend` calling `libpcsclite`, `static_assert` checks against `<winscard.h>`, bounded `SCardListReaders` parsing, chunked interruptible sleep | `libpcsclite`, `<winscard.h>` |
| `src/reader_monitor.{hpp,cpp}` | Lifecycle state machine (`NeedContext` -> `NeedReader` -> `Monitoring`), capped exponential backoff, clean disconnect/outage recovery | Standard library only |
| `src/main.cpp` | CLI parsing, `sigaction` signal handling (`SIGINT`, `SIGTERM`, `SIGHUP`), `DualLogger`, summary output | Standard library, POSIX signals |

## Monitor State Machine

```text
NeedContext --(establishContext OK)--> NeedReader --(exactly 1 match)--> Monitoring
     ^                                      |  ^                              |
     |                                      |  +---(reader loss / bad flags)--+
     +--(service loss / Error / unexpected cancel)----------------------------+
```

- When `pcscd` stops or IPC fails (`SCARD_E_NO_SERVICE`, `SCARD_E_SERVICE_STOPPED`, `SCARD_E_INVALID_HANDLE`, `SCARD_F_COMM_ERROR`, `SCARD_F_INTERNAL_ERROR`), the monitor releases the old context, resets filter state, logs a warning, and retries with backoff doubling from `--retry-ms` up to `5000 ms`.
- When the reader disappears or reports `UNKNOWN`, `UNAVAILABLE`, `IGNORE`, or contradictory flags, the monitor resets filter state and returns to `NeedReader`.
- Every reconnect resets filter state to disarmed so a card resting on the reader during reconnection is not emitted as a false fresh presentation.

## Key Engineering Decisions

### 1. PC/SC Lite and C++17 CLI instead of raw `libusb` or Qt GUI
The OMNIKEY 5122 is a standard USB CCID reader, and both the Buildroot SDK and target OS already ship PC/SC Lite 2.1.0 with `ifd-ccid` supporting `076b:5412`. Using `libpcsclite` avoids writing custom USB/CCID protocol code and keeps the same source compilable on x86_64 Linux and ARMv7. A console binary matches the embedded target role and avoids Qt runtime overhead.

### 2. Direct external GCC 14.2.1 toolchain instead of Buildroot host wrappers
The Buildroot SDK host wrapper binaries (`$SDK/bin/...`) failed on the development laptop with `CPU ISA level is lower than required` because those wrappers required `x86-64-v4` instructions while the host CPU supported up to `x86-64-v3`. Invoking the bundled external compiler (`opt/ext-toolchain/bin/arm-none-linux-gnueabihf-g++`) directly with `--sysroot` avoided the wrapper issue and produced working ARMv7 hard-float binaries matching target `glibc 2.40`.

### 3. Status-only ATR retrieval and application debounce instead of `SCardConnect`
Persistent `SCardConnect` sessions tested in v0.3 required elevated Polkit `access_card` authorization on WSL2 and still dropped out during direct card contact. Reading ATR bytes directly from `SCARD_READERSTATE.rgbAtr` inside `SCardGetStatusChange` eliminates `SCardConnect` and `SCardTransmit`, avoids sending APDUs, and pairs cleanly with application-level presence/removal debouncing.

### 4. Legacy `scp -O` and native `--log-file`
The Buildroot target ships `/bin/scp` without an SFTP subsystem, so modern OpenSSH `scp` fails unless invoked with `-O`. Running remote sessions directly via `exec ./smartcard-reader-arm --log-file ...` removes the `tee` pipe that previously broke on `Ctrl+C` and ensures the shutdown summary reaches both the terminal and log file.

### 5. NanoPi NEO as the application host
USB passthrough into WSL2 was useful for early development, but the final architecture runs the C++ binary directly on the NanoPi NEO with the OMNIKEY 5122 connected to its USB host port. A laptop is used only for SSH administration, optional monitoring, or power during bench testing.
