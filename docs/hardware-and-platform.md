# Hardware and Platform Specifications

All specifications below were verified directly from target read-only inspection, SDK headers, or reader hardware enumeration.

## Hardware Visuals (AI-Assisted)

The images below are AI-assisted visualizations based on original hardware photographs. Fine PCB details, silkscreen text, and component markings may differ from the physical boards; they are not engineering drawings or operational evidence. Unedited hardware photographs remain separate from these assets.

### NanoPi NEO Carrier Board

![NanoPi NEO carrier board AI-assisted visualization](../assets/nanopi-neo.webp)

### HID Global OMNIKEY 5122 (Front)

![OMNIKEY 5122 front AI-assisted visualization](../assets/omnikey-front.webp)

### HID Global OMNIKEY 5122 (Back)

![OMNIKEY 5122 back AI-assisted visualization](../assets/omnikey-back.webp)

## Target Single-Board Computer

| Item | Verified Value |
|---|---|
| Board model (Device Tree) | FriendlyARM NanoPi NEO |
| Architecture / CPU | `armv7l`, 4 cores (ARMv7 rev 5, Allwinner sun8i family) |
| RAM | `495 MiB` total (`~455 MiB` available at idle inspection) |
| Swap | `0` |
| Storage | `/dev/mmcblk1` (`7,634,944 KiB`, ~8 GB nominal eMMC; `MMC` type with `boot0`/`boot1` partitions) |
| Root filesystem | `/dev/mmcblk1p2`, ext4 (`5.9G` total, `158M` used, `5.4G` available at inspection) |
| Operating system | Buildroot `2025.02.19` |
| Kernel | Linux `6.6.161` SMP (`armv7l`) |
| Init system | `systemd` (socket activation enabled for `pcscd.socket`) |
| C runtime / loader | `glibc 2.40` (`/lib/ld-linux-armhf.so.3`, Arm GNU Toolchain `14.2.Rel1`) |
| C++ runtime | `libstdc++.so.6.0.33` (exports `GLIBCXX_3.4.32`) |
| Smart card daemon & library | PC/SC Lite `2.1.0` (`/sbin/pcscd`, `libpcsclite.so.1.0.0`) |
| CCID bundles | `ifd-ccid.bundle` and `ifd-acsccid.bundle` installed |
| Transfer utility | `/bin/scp` (legacy SCP only; no SFTP subsystem) |

Not installed on target: `g++`, `pcsc_scan`, `lsblk`, `getconf`.

Note: A physical 4 GB microSD slot was observed on the assembly, but no microSD block device appeared in Linux block listings during inspection; the exact bootloader/microSD role was not confirmed.

## Contactless Smart Card Reader

| Item | Verified Value |
|---|---|
| Model | HID Global OMNIKEY 5122 Reader Board |
| USB VID:PID | `076b:5412` |
| USB device type | USB Composite Device exposing two CCID interfaces |
| Contactless interface | Contains `5122CL` (selected by default) |
| Contact interface | Contains `5122` (unused in this project) |
| RF standard (datasheet) | 13.56 MHz contactless, USB CCID, ISO/IEC 14443 A/B, ISO/IEC 15693 |

## Development Host Environment

| Item | Value |
|---|---|
| Host OS | Windows with PowerShell 5.1 + WSL2 Ubuntu 26.04.1 LTS |
| Native compiler | `g++ 15.2.0` |
| Native PC/SC stack | `pcscd` / `libpcsclite1` `2.4.1`, `libccid` `1.7.1`, `pcsc-tools` `1.7.4` |
| USB forwarding (early bench) | `usbipd-win 5.3.0` |
| Cross-compiler | Arm GNU Toolchain `14.2.Rel1` (GCC `14.2.1 20241119`) |
| Emulation check | `qemu-user 10.2.1` (`qemu-arm`) |
