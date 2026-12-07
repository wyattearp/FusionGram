# Agent Instructions: Yaesu FTM-300D MH-85A11U Emulator & Wireless Bridge (FusionGram)

## Objective

Build a wireless bridge (Raspberry Pi + standalone **ESP32-S3-DevKitC-1-N16R8**) that lets a smartphone browser transmit **320×240 baseline JPEGs** over **Yaesu C4FM Snapshot (Data FR)** by emulating a physical [Yaesu MH-85A11U](https://www.rigpix.com/microphones/yaesu_mh85a11u.htm) camera microphone on the **10-pin Mini-USB DATA jack (`J2180`)** of the **FTM-300D control head**.

---

## Ground Rules & Verified Architecture

1. **No guessing protocol bytes or pinouts.** All protocol and electrical facts are traced directly to `FTM-300D_SUB_ver12(ENG).exe` (4 MB Renesas RX64M `R5F564MLDDFB` @ `0xFFC00000-0xFFFFFFFF`) and `FTM-300DE_DR_serv_2020.pdf` (`PANEL-1` schematic, p. 47).
2. **Native USB, Not UART (Phase 1 Discovery):**
   - `J2180` (`P1091456`) is a **10-pin Mini-USB** jack accepting a standard 5-pin **Mini-B** plug on pins 1-5 (`VBUS`, `D-`, `D+`, `NC`, `GND`) wired straight to RX64M `USB0`.
   - **FTM-300D Control Head = USB 2.0 Full-Speed Device** (`VID=0x26AA`, `PID=0x0000`, `bcdDevice=0x0100`, class `0xFF/0x01/0x00`, `EP2 OUT` Bulk 64 B, `EP1 IN` Interrupt 64 B).
   - **MH-85A11U / Pi / ESP32-S3 = USB Host** (drives +5 V onto `VBUS` Pin 1 to trigger `VBINT` → `DPRPU`).
   - **Critical Firmware Quirk:** Only a USB Bus Reset (`DVST`) clears `PIPE1`'s `SQCLR` toggle bit; keep a single persistent USB Host session or issue a bus reset before `SET_CONFIGURATION` to avoid dropping the first 64 B (`FFD8` SOI header).
3. **Unified Single-Source Web UI (`ui/`):**
   - `ui/{index.html,style.css,app.js}` runs client-side `<canvas>` 320×240 baseline JPEG encoding, camera capture, pan/zoom/rotate, opt-in callsign stamp (OFF by default, `N0CALL` / gitignored `callsign.txt`), and unverified-USB descriptor dump + bypass.
   - Served directly by Raspberry Pi / `--mock` (`fusiongram/server.py`) and auto-bundled into ESP32-S3 flash via `firmware/scripts/bundle_ui.py`.
4. **Target Image Format:** Baseline JPEG (`SOF0` `0xFF 0xC0`), `320×240` (QVGA), bounded by `0xFF 0xD8` / `0xFF 0xD9`, under `0x14000` (81,920 B hard cap in external SRAM `0x070E1000`; default target `18 KB` for ~20 s C4FM TX).

---

## Current Status & Deliverable Checklist

### Phase 1: Sub CPU Firmware RE & Live Protocol Verification - **DONE**
- [x] Unpacked 4 MB `FTM-300D_SUB_ver12.bin` (patched `porkchop` for 4 MB RX64M flash) and labeled Ghidra DB (`re/ghidra_proj/FTM300D_SUB`, gitignored).
- [x] Documented complete byte-level USB protocol (`0xD1`-`0xD4`, `EP2 OUT`, `EP1 IN`, `DATA0/DATA1` `SQCLR` quirk) in [docs/mh85a11u_protocol.md](docs/mh85a11u_protocol.md).
- [x] Verified live enumeration (`26aa:0000`), `0xD4`/`EP1 IN`, LCD preview (`0xD1`→`EP2`→`0xD2`), and live C4FM RF transmit (`0xD3`) on RPi 5 → FTM-300DR.
- [x] Audited internal Bluetooth (`BTM770P` / CSR8670, HFP/HSP only) and Main Body rear 10-pin Mini-DIN (RS-232/packet/WIRES-X only); logged future research notes in `docs/`.

### Phase 2: Hardware Interface & Electrical Verification - **DONE**
- [x] Documented verified `J2180` 10-pin Mini-USB pinout (`VBUS` 5 V @ 0.5 A out via `VBUSCONT`/`F2180`, `D-`, `D+`, `GND`, `SW9V`, `MIC`/`USBPTT`), Pi/Pi Zero W OTG wiring, and ESP32-S3 USB-OTG Host notes in [docs/hardware_interface.md](docs/hardware_interface.md).
- [x] Verified live ESP32-S3-DevKitC-1-N16R8 single-cable radio-powered operation off `J2180` Pin 1 (`VBUS` 5 V from FTM-300D, `USB-OTG` pad open) + live enumeration.
- [ ] *(Optional future PCB)* Measure `J2180` Pin 6 (`SW9V`) open-circuit voltage & current limit if building a 10-pin revision with Pin 9 analog `MIC/USBPTT`.

### Phase 3: Software, Firmware, Tests & CI - **DONE**
- [x] `fusiongram/` - Raspberry Pi + `--mock` HTTP server, Pillow potatoizer, thread-safe PyUSB Host client, unverified-USB safety gate.
- [x] `ui/` - Unified mobile Web UI (camera button, pan/zoom/rotate, target KB slider, opt-in callsign stamp, unverified-device warning + bypass).
- [x] `firmware/` - PlatformIO ESP-IDF (`espressif32@6.7.0`) project for `ESP32-S3-DevKitC-1-N16R8` (`mh85_core` C11 lib, Core 1 `usb_host_yaesu`, Core 0 SoftAP `FusionGram-<mac6>` + captive portal `http://fusiongram.internal/` + `bundle_ui.py`).
- [x] `tests/` & `firmware/test/` - 9/9 Python `unittest` passing + 5/5 native Unity mock-FTM-300D tests passing + live `tests/test_usb_send.py` CLI.
- [x] `.github/workflows/ci-release.yml` & `web/` - Green CI (tests, ESP32-S3 build + `merge_bin`, GitHub Releases on `v*` tags, live `ESP Web Tools` browser flasher at https://blog.hackerforhire.org/FusionGram/).
- [x] Verified AITRIP `ESP32-S3-DevKitC-1-N16R8` via Web Flasher (`COM`/`UART` port) and live end-to-end camera capture → JPEG upload → C4FM RF transmit on FTM-300DR off single USB-C-to-Mini-USB cable (`USB` port).
- [ ] *(Backlog)* Design a slimmer, FusionGram-specific 3D-printed case (e.g., potato motif) to replace the bulky [44-pin DevKitC-1 case](https://www.crealitycloud.com/model-detail/esp32-s3-dev-board-case-44-pins?source=3).
- [ ] *(Backlog)* Test JPEG polyglot/MPF (320×240 preview + HD trailer past `0xFF 0xD9`) over live C4FM Data FR.
