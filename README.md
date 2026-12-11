# FusionGram

**FusionGram** celebrates turning a modern smartphone photo into a glorious **320×240 QVGA potato** - and transmitting it over **Yaesu System Fusion (C4FM Snapshot / Data FR)** on an **FTM-300D** without a physical MH-85A11U camera microphone.

One shared mobile Web UI (`ui/`) runs identically on:
- **ESP32-S3-DevKitC-1-N16R8** *(verified on FTM-300DR - 100% radio-powered via a single standard USB-C-to-Mini-USB cable!)*
- **Raspberry Pi / Pi Zero W** *(Pi verified on FTM-300DR, Zero needs tested with OTG cable)*
- **Local `--mock` dev server** *(test UI & unverified-device safety gate with zero radio hardware)*

---

## Features

- **Browser-side 320×240 QVGA Potatoizer (`ui/`):** Choose from gallery or snap directly with the phone camera (`📷`), drag-to-pan, zoom (`1.0×-3.0×`), rotate 90°, crop 4:3 or letterbox, and tune target JPEG size (`8-60 KB`, default `18 KB`, radio hard cap `79 KB`).
- **Opt-in Callsign Stamp:** Off by default (C4FM already transmits your callsign natively); enable the checkbox to burn a callsign (e.g. `DE KD8AQS`) into the corner of the JPEG. Defaults to `N0CALL` in SCM or reads from a gitignored `callsign.txt`.
- **Separate Radio Controls:** **Preview on Radio** (`0xD1`→`EP2`→`0xD2` for native Save/Send prompt), **Transmit RF** (`0xD3`), and **Preview + Auto-TX** (`3.5 s` settle).
- **Unverified USB Safety Gate:** Automatically recognizes verified `26AA:0000` (`FF/01`) FTM-300D units; blocks unknown/other Yaesu PIDs by default, dumps the full USB descriptor (with one-tap copy for reporting new models), and requires an explicit per-session bypass to proceed.

---

## Option 1: ESP32-S3 Standalone Dongle *(Verified - Single Cable, Radio-Powered)*

Turns a ~\$7 [**ESP32-S3-DevKitC-1-N16R8**](https://link.amazon/B0cJsx5ZY) *(3-pack - might as well build one for you and your friends!)* (16 MB Flash, 8 MB Octal PSRAM, dual USB-C) into a self-contained, **radio-powered** Wi-Fi SoftAP + USB Host dongle with **zero external power**:
- **Single Cable:** Plug a standard 5-pin [**USB-C-to-Mini-USB** data cable](https://www.amazon.com/dp/B0DPJ2Q4Q9) *(also a 3-pack)* from the ESP32-S3's **`USB`** (OTG) port straight into the FTM-300D control-head `J2180` DATA jack (leave the board's `USB-OTG` solder pad **open** - the radio powers the ESP32-S3 via `VBUS` Pin 1).
- **Core 1:** ESP-IDF native USB-OTG Host (`GPIO19`/`GPIO20`) speaking `26AA:0000` (`0xD1`-`0xD4`, `EP2 OUT`, `EP1 IN`).
- **Core 0:** Wi-Fi SoftAP (`SSID: FusionGram-<mac6>`, e.g. `FusionGram-c27bac`, password `fusiongram`) + captive portal (`UDP :53` + HTTP `302` → `http://fusiongram.internal/`) serving the exact same `ui/` web app (auto-bundled at build time via `firmware/scripts/bundle_ui.py`).

### 1-Click Browser Flasher (No Dev Tools Needed)
Plug the ESP32-S3 **`COM`** / **`UART`** USB-C port into Chrome or Edge and flash directly from GitHub Pages *(if using the `USB` port instead, hold `BOOT`, tap `RST`, and release `BOOT` to enter bootloader mode)*:
- **Web Flasher:** https://blog.hackerforhire.org/FusionGram/

### Build & Test Locally (PlatformIO)
```bash
cd firmware

# Run native host-side Unity tests against the mock FTM-300D USB device
pio test -e native

# Build & flash ESP32-S3-DevKitC-1-N16R8 (via COM / UART USB-C port)
pio run -e esp32-s3-devkitc-1 -t upload
```

### Enclosure (3D-Printed Case)
- **Current off-the-shelf case:** [ESP32-S3 Dev Board Case (44 pins)](https://www.crealitycloud.com/model-detail/esp32-s3-dev-board-case-44-pins?source=3) *(works, though bulkier/more plastic than needed - a slimmer FusionGram-specific potato case is planned)*.

See [docs/hardware_interface.md](docs/hardware_interface.md) for the `J2180` Mini-USB pinout, `COM`/`UART` vs `USB` port details, and RF/ESD notes.

---

## Option 2: Raspberry Pi Setup & Usage *(Verified)*

### Prerequisites
- Yaesu **FTM-300DR / FTM-300DE** powered ON normally (not in firmware-update mode) with a microSD card installed.
- Raspberry Pi on a **stable 5 V wall/car supply** (under-powered battery supplies can trip Pi 5 USB over-current).
- A **data-capable USB-A to Mini-USB (Mini-B)** cable plugged into the **FTM-300D control-head DATA jack (`J2180`, 10-pin Mini-USB)**.
  - Verify enumeration: `lsusb | grep 26aa` → `ID 26aa:0000 Yaesu Musen`.

### 1. Install
```bash
git clone https://github.com/wyattearp/FusionGram.git
cd FusionGram
python3 -m venv venv
./venv/bin/pip install -r requirements.txt
```

> **Raspberry Pi Zero W (ARMv6) tip:** Use system packages instead of compiling Pillow, and connect via a standard **Micro-USB OTG adapter** on the Zero's `USB` port (5 V on `PWR IN` - zero cable hacking):
> ```bash
> sudo apt-get update && sudo apt-get install -y python3-usb python3-pil
> python3 -m fusiongram --host 0.0.0.0 --port 8080
> ```

### 2. USB Permissions (`udev` rule)
```bash
sudo cp deploy/99-yaesu.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=usb
```

### 3. Run
```bash
# Real FTM-300D over USB
./venv/bin/python -m fusiongram --host 0.0.0.0 --port 8080

# Local UI testing without radio hardware (verified | unverified | disconnected)
./venv/bin/python -m fusiongram --host 0.0.0.0 --port 8080 --mock verified
```
Open `http://<pi-ip>:8080` (or `http://<pi-hostname>.local:8080`) on your phone. *(If the Pi runs `nftables`/`ufw`, allow inbound TCP `8080`.)*

### 4. Auto-Start on Boot (Optional `systemd`)
Adjust `User` and `WorkingDirectory` in [deploy/fusiongram.service](deploy/fusiongram.service) if needed:
```bash
sudo cp deploy/fusiongram.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now fusiongram
```

---

## Tests & CLI Probe

```bash
# Offline Python unit tests (potatoizer, mock USB protocol, unverified bypass, HTTP API)
python3 -m unittest tests/test_fusiongram.py -v

# Live USB Host probe (read-only)
./venv/bin/python tests/test_usb_send.py --probe-only

# Live preview only (no RF TX)
./venv/bin/python tests/test_usb_send.py --gen --no-d3

# Live preview + 3.5s settle + C4FM TX trigger
./venv/bin/python tests/test_usb_send.py --gen
```

---

## Hardware & Protocol Research Summary

Derived directly from the unpacked FTM-300D Sub CPU firmware (`FTM-300D_SUB_ver12(ENG).exe`, 4 MB Renesas RX64M `R5F564MLDDFB` @ `0xFFC00000-0xFFFFFFFF`) and the FTM-300DR/DE Technical Supplement (`PANEL-1` schematic, p. 47), then verified on live RF.

Full specifications:
- [docs/mh85a11u_protocol.md](docs/mh85a11u_protocol.md) - Byte-level USB protocol, descriptors, and firmware call chain
- [docs/hardware_interface.md](docs/hardware_interface.md) - `J2180` 10-pin Mini-USB pinout, ESP32-S3/Pi wiring, and future `BTM770P` (CSR8670) / SUB patching research notes
- [docs/custom_pcb_design.md](docs/custom_pcb_design.md) - Cable-less "Side-Flag" ESP32-S3 PCB architecture, power tree, and BOM
- [docs/roadmap.md](docs/roadmap.md) - Mark 1.5, Mark 2 (`SUB` `0xD5`+ / RX64M USB Boot Mode / GM & APRS messaging), and Mark 3 roadmap

### Key Verified Findings
- **Native USB, Not UART:** `J2180` (`P1091456`) routes pins 1-5 (`VBUS`, `D-`, `D+`, `NC`, `GND`) directly to RX64M `USB0`.
- **Radio-Powered `VBUS` (Pin 1):** At boot (`main_init` `0xFFF1A779` → `FUN_fff1c327(1)`), the FTM-300D sets `VBUSCONT` HIGH, supplying **+5 V (0.5 A fused via `F2180`)** on `J2180` Pin 1. A standard 5-pin USB-C-to-Mini-USB cable powers the ESP32-S3 directly off the radio with zero external power or 10-pin hardware.
- **USB Role Reversal:** **FTM-300D = USB 2.0 Full-Speed Device** (`VID=0x26AA`, `PID=0x0000`, `bcdDevice=0x0100`, class `0xFF/0x01/0x00`); **MH-85A11U / Pi / ESP32-S3 = USB Host**.
- **Endpoints & Vendor Control Requests:**
  - `EP2 OUT` (`0x02`, Bulk, 64 B): Raw baseline JPEG bytes into external SRAM `0x070E1000` (cap `0x14000` = 81,920 B).
  - `EP1 IN` (`0x81`, Interrupt, 64 B, 25 ms): `[0x01, resolution, quality]`.
  - `0xD4` (IN 1 B): quality (`10`/`50`/`90`); `0xD1` (OUT, 24-bit `len`): start transfer; `0xD2` (OUT): end transfer (LCD preview + SD save); `0xD3` (OUT `1` → 300 ms → `0`): Image Transfer (C4FM RF TX) trigger.
- **`DATA0/DATA1` `SQCLR` Quirk:** Only a USB Bus Reset (`DVST`) resets `PIPE1`'s data toggle in Yaesu's firmware; always keep one persistent USB Host session or issue a bus reset before `SET_CONFIGURATION` to avoid silently dropping the first 64 B (`FFD8` SOI header).

---

## Repository Structure

```text
FusionGram/
├── ui/
│   ├── index.html         # Shared mobile Web UI (Pi, --mock, and bundled into ESP32-S3)
│   ├── style.css
│   └── app.js             # Client-side <canvas> 320x240 potatoizer, camera, pan/zoom/rotate
├── fusiongram/
│   ├── __main__.py        # CLI entry point (python3 -m fusiongram [--mock ...])
│   ├── potato.py          # Server-side 320x240 baseline JPEG encoder & validator
│   ├── protocol.py        # Thread-safe MH-85A11U USB Host client + MockUsbTransport
│   └── server.py          # Zero-dependency HTTP server serving ui/ and /api/*
├── firmware/
│   ├── platformio.ini     # esp32-s3-devkitc-1 (espressif32@6.7.0) + native Unity env
│   ├── scripts/bundle_ui.py  # Pre-build script bundling ../ui/* into C header
│   ├── lib/mh85_core/     # Portable C11 JPEG validator & MH-85A11U protocol library
│   ├── src/               # ESP32-S3 USB Host driver + SoftAP HTTP server
│   └── test/              # Native Unity tests against mock FTM-300D USB device
├── web/                   # ESP Web Tools GitHub Pages flasher (index.html + manifest.json)
├── deploy/                # udev rule (99-yaesu.rules) & systemd unit (fusiongram.service)
├── docs/                  # protocol, hardware, custom PCB & roadmap docs
├── tests/                 # Python unit tests & live USB CLI test script
└── .github/workflows/     # CI test, ESP32-S3 build + merge_bin, Pages deploy, and Releases
```

---

## Credits & References

- **[landaire/porkchop](https://github.com/landaire/porkchop)** & [Reversing Yaesu Firmware Encryption](https://landaire.net/reversing-yaesu-firmware-encryption/) - Yaesu `RES_UPDATE_INFO` decryption algorithm (adapted locally for the FTM-300D's 4 MB RX64M flash).
- **[redballoonsecurity/rx-proc-ghidra](https://github.com/redballoonsecurity/rx-proc-ghidra)** - Renesas RXv2/RXv3 SLEIGH processor module for Ghidra.
- **[Ghidra](https://github.com/NationalSecurityAgency/ghidra)** - Disassembly, cross-reference analysis, and decompilation.
- **[ESP Web Tools](https://esphome.github.io/esp-web-tools/)** - Browser-based WebSerial flashing for ESP32-S3.
- **Yaesu FTM-300DR/DE Technical Supplement** ([radiomanual.info](http://www.radiomanual.info/schemi/YAESU_VU/FTM-300DE_DR_serv_2020.pdf)) - `PANEL-1` schematic (`J2180`, `Q2080`, `MD2301`).
- **[RigPix - Yaesu MH-85A11U](https://www.rigpix.com/microphones/yaesu_mh85a11u.htm)** & Yaesu MH-85A11U / FTM-300DR Manuals - QVGA `320×240` baseline JPEG specs and button behavior.
- **[PyUSB](https://github.com/pyusb/pyusb)** & **[Pillow](https://github.com/python-pillow/Pillow)** - USB Host transport and JPEG processing on Raspberry Pi.
