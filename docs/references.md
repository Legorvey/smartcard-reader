# References and Acknowledgements

## Technical Specifications and Documentation

These specifications and upstream manuals directly inform the implementation:

- **PC/SC Lite (`libpcsclite`)** by Ludovic Rousseau. Client library (`BSD-3-Clause`) providing `<winscard.h>` and `SCardGetStatusChange`. Source/docs: https://pcsclite.apdu.fr/
- **CCID Driver (`libccid`)** supported readers list and release history (OMNIKEY 5122 `076b:5412` added in v1.4.28): https://ccid.apdu.fr/
- **Linux Kernel USB Error Codes** (`-71` / `EPROTO` diagnostics): https://docs.kernel.org/6.8/driver-api/usb/error-codes.html
- **HID Global OMNIKEY 5122** reader board documentation (USB CCID, 13.56 MHz contactless ISO/IEC 14443 A/B and ISO/IEC 15693).
- **FriendlyARM NanoPi NEO** hardware platform specifications (Allwinner sun8i / ARMv7).

## Background Research

Copyrighted PDFs are not included in this repository.

1. **Bejo, A., Hamzah, M. F., & Suwastono, A. (2017).** "Perancangan Smart Card Reader Menggunakan STM32F4 Discovery Kit." *JNTETI*, Vol. 6, No. 3, pp. 342-351 (ISSN 2301-4156).
   - Covers introductory ISO/IEC 7816-4 APDU framing for a contact-card STM32F4 reader. It serves as conceptual background for smart card communication only; this project uses a contactless USB CCID reader and PC/SC Lite status monitoring rather than APDU exchanges.

## Acknowledgements

Developed during an embedded systems engineering internship at PT INTI using hardware and an existing Buildroot Linux runtime supplied for evaluation. Open-source dependencies referenced at build or runtime remain the property of their respective maintainers.
