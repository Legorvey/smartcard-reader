# Cross-Compilation Workflow

This repository does not include SDK archives, extracted toolchains, sysroot libraries, or precompiled binaries. Store the cross-compilation SDK outside the repository as an external development resource.

## Required Toolchain and Verified Versions

| Component | Verified Version |
|---|---|
| Target SDK | Buildroot `2025.02.19` SDK (`arm-buildroot-linux-gnueabihf_sdk-buildroot`) |
| External cross-compiler | Arm GNU Toolchain `14.2.Rel1` (`arm-none-linux-gnueabihf-g++`, GCC `14.2.1 20241119`) |
| Target dynamic loader | `/lib/ld-linux-armhf.so.3` (ARMv7 hard-float) |
| Target C runtime | `glibc 2.40` |
| Target C++ runtime | `libstdc++.so.6.0.33` (exports `GLIBCXX_3.4.32`) |
| Target smart card library | PC/SC Lite `2.1.0` (`libpcsclite.so.1`, `BSD-3-Clause`) |
| Emulation verification | `qemu-user 10.2.1` (`qemu-arm`) |

## SDK Layout and Relocation

After extracting the Buildroot SDK outside the repository, run its relocation script once inside Linux/WSL:

```bash
cd /path/to/arm-buildroot-linux-gnueabihf_sdk-buildroot
./relocate-sdk.sh
```

Expected layout and environment variables:

```bash
SDK="/path/to/arm-buildroot-linux-gnueabihf_sdk-buildroot"
EXT_CXX="$SDK/opt/ext-toolchain/bin/arm-none-linux-gnueabihf-g++"
EXT_READELF="$SDK/opt/ext-toolchain/bin/arm-none-linux-gnueabihf-readelf"
SYSROOT="$SDK/arm-buildroot-linux-gnueabihf/sysroot"
```

## Why Direct External Toolchain Invocation Is Used

On a Buildroot SDK built on a newer CPU, host wrapper binaries under `$SDK/bin/` can require `x86-64-v4` instructions and fail on `x86-64-v3` machines with:

```text
CPU ISA level is lower than required
```

For a console C++17 application that links only `libpcsclite` and standard libraries, invoke `$EXT_CXX` directly with `--sysroot="$SYSROOT"`. The `Makefile` passes `-fdebug-prefix-map` flags so local build and SDK paths are not embedded in debug sections.

## Reproducible Compilation Commands

Native build and tests on Linux (no SDK required):

```bash
make
```

From Windows PowerShell (runs inside WSL using a temporary Linux-native build workspace so POSIX permissions and build speed are preserved):

```powershell
.\scripts\build-wsl.ps1
.\scripts\build-wsl.ps1 -Arm -Sdk /path/to/arm-buildroot-linux-gnueabihf_sdk-buildroot
```

Full cross-compilation, ELF/QEMU verification, and SHA256 generation via `Makefile`:

```bash
SDK=/path/to/arm-buildroot-linux-gnueabihf_sdk-buildroot make all-arm
```

Individual targets:

```bash
SDK=/path/to/arm-buildroot-linux-gnueabihf_sdk-buildroot make arm
SDK=/path/to/arm-buildroot-linux-gnueabihf_sdk-buildroot make check-arm
SDK=/path/to/arm-buildroot-linux-gnueabihf_sdk-buildroot make sha256
```

Equivalent direct cross-compiler command:

```bash
"$EXT_CXX" \
    --sysroot="$SYSROOT" \
    -std=c++17 \
    -Wall -Wextra -Wpedantic -O2 \
    -fdebug-prefix-map="$(pwd)"=. \
    -fdebug-prefix-map="$SDK"=/sdk \
    -I"$SYSROOT/usr/include/PCSC" \
    src/atr_profile.cpp \
    src/card_filter.cpp \
    src/pcsc_backend.cpp \
    src/reader_monitor.cpp \
    src/main.cpp \
    -L"$SYSROOT/usr/lib" \
    -lpcsclite \
    -pthread \
    -o build-arm/smartcard-reader-arm
```

## Verification Checks

`make check-arm` runs:

1. `file build-arm/smartcard-reader-arm` (expects `ELF 32-bit LSB executable, ARM, EABI5 version 1 (SYSV), dynamically linked, interpreter /lib/ld-linux-armhf.so.3`).
2. `readelf -d` listing `NEEDED` entries (`libpcsclite.so.1`, `libstdc++.so.6`, `libm.so.6`, `libgcc_s.so.1`, `libc.so.6`).
3. `qemu-arm -L "$SYSROOT" "$SYSROOT/lib/ld-linux-armhf.so.3" --list build-arm/smartcard-reader-arm` confirming zero `not found` libraries.
4. `qemu-arm -L "$SYSROOT" build-arm/smartcard-reader-arm --version` printing `Smart Card Reader Monitor v0.8`.

If distributing compiled release binaries separately, strip debug symbols after verification (`arm-none-linux-gnueabihf-strip`).

## External Resource Policy

Keep SDK archives, extracted toolchains, sysroot libraries, and generated binaries outside the Git repository. Buildroot (GPL-2.0+), GCC (GPL-3.0+), and glibc (LGPL-2.1+) carry redistribution obligations that do not belong in this source repository.
