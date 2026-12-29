# USB and Driver Diagnostics

## Legacy Host Check (Debian 9 Stretch)

On an initial read-only test machine running Linux `4.9.0-7-amd64`, `pcscd 1.8.20-1`, and `libccid 1.4.26-1`:

- `lsusb` enumerated `076b:5412` normally.
- `pcsc_scan` stayed stuck at `Waiting for the first reader...`.
- Inspecting upstream CCID release notes confirmed OMNIKEY 5122 (`076b:5412`) support was added in `libccid 1.4.28`, which postdated Debian 9's packaged driver.

The legacy host was left unmodified, and development moved to WSL2 Ubuntu with `libccid 1.7.1`.

## Windows and WSL2 USB Passthrough

- On Windows, the reader enumerated directly as one USB Composite Device with two `Microsoft Usbccid Smartcard Reader (WUDF)` interfaces.
- Using `usbipd-win 5.3.0`, the device was bound and attached into WSL2 Ubuntu (`pcscd 2.4.1`, `libccid 1.7.1`).
- Both `5122CL` (contactless) and `5122` (contact) interfaces appeared immediately once Polkit access was configured.

## Polkit Access on WSL2

Because WSL2 sessions do not hold an active console seat (`allow_inactive=no`), `pcscd` rejected `SCardEstablishContext` with `Access denied` (`org.debian.pcsc-lite.access_pcsc`). Adding a minimal account-scoped Polkit rule permitting `access_pcsc` resolved status-only monitoring (`v0.1`, `v0.2`, `v0.4` through `v0.8`). A temporary reader-scoped rule for `access_card` was used only during v0.3 `SCardConnect` testing and then removed.

## NanoPi NEO USB Host Enumeration

Initial direct connection attempts on the NanoPi carrier board failed to enumerate both the OMNIKEY 5122 and a second USB test peripheral (a wireless mouse receiver):

- `lsusb` listed only the four EHCI and four OHCI root hubs.
- Kernel messages reported `Cannot enable. Maybe the USB cable is bad?`, `device descriptor read/64, error -71`, `device not accepting address ... error -71`, and `unable to enumerate USB device`.
- Controller inspection identified the EHCI/OHCI pair `1c1c000.usb` and `1c1c400.usb`. OHCI port status transitioned from `0000.0100 power` to `0000.0301 lowspeed power connect`, showing physical attach sensing without successful enumeration.
- Device Tree nodes `usb0-vbus`, `usb1-vbus`, and `usb2-vbus` were disabled while USB PHY was enabled (which can be intentional on carriers with fixed power rails).

Later bench runs successfully enumerated `076b:5412` on Bus 005 and executed `v0.5` through `v0.7` natively against the reader. However, the exact root cause of the earlier `error -71` enumeration failures was not isolated, and repeated cold-boot USB reliability remains untested.

Do not blindly enable Device Tree VBUS nodes or modify GPIO/power-regulator configurations without verifying the carrier schematic and measuring power rails safely.
