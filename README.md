# FusionGram

**FusionGram** celebrates turning a modern smartphone photo into a glorious **320×240 QVGA potato** — and transmitting it over **Yaesu System Fusion (C4FM Snapshot / Data FR)** on an **FTM-300D** without a physical MH-85A11U camera microphone.

It runs as a lightweight Python mobile web app on a **Raspberry Pi** (or any Linux host) plugged directly into the FTM-300D control head's DATA jack with a standard data USB cable.

---

## How It Works

1. Open the FusionGram web page on your phone (no app install required).
2. Pick or snap a photo, add an optional callsign stamp (e.g. `DE KD8AQS`), and tune the target JPEG size (default `18 KB`, hard radio cap `79 KB`).
3. Tap **Preview on Radio** to push the 320×240 baseline JPEG into the FTM-300D over USB (the radio displays the preview with its native Save/Send prompt).
4. Tap **Transmit RF** (or use **Preview + Auto-TX**) to pulse the radio's Image Transfer trigger (`0xD3`) and transmit over C4FM Data FR.

---

## Raspberry Pi Setup & Usage

### Prerequisites
- Yaesu **FTM-300DR / FTM-300DE** powered ON normally (not in firmware-update mode) with a microSD card installed.
- Raspberry Pi (tested on RPi 5) on **wall power / stable 5 V supply** — battery/under-powered USB ports can trip USB over-current.
- A **data-capable USB-A to Mini-USB (Mini-B)** cable connected from a Pi USB-A port to the **FTM-300D control-head DATA jack (`J2180`, 10-pin Mini-USB)**.
  - Verify enumeration: `lsusb | grep 26aa` should show `ID 26aa:0000 Yaesu Musen`.

### 1. Install
```bash
git clone https://github.com/wyattearp/FusionGram.git
cd FusionGram
python3 -m venv venv
./venv/bin/pip install -r requirements.txt
```

> **Raspberry Pi Zero W (ARMv6) tip:** Use system packages instead of compiling Pillow from pip, and connect via a standard **Micro-USB OTG adapter** on the Zero's `USB` port (with 5 V on `PWR IN` — zero cable hacking needed):
> ```bash
> sudo apt-get update && sudo apt-get install -y python3-usb python3-pil
> python3 -m fusiongram --host 0.0.0.0 --port 8080
> ```
> For portable/mobile use without a router, you can also run `hostapd` + `dnsmasq` on the Zero W to broadcast a standalone `FusionGram` Wi-Fi hotspot.

### 2. USB Permissions (udev rule)
```bash
sudo cp deploy/99-yaesu.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=usb
```

### 3. Run
```bash
./venv/bin/python -m fusiongram --host 0.0.0.0 --port 8080
```
Open `http://<pi-ip>:8080` (or `http://<pi-hostname>.local:8080`) on your phone.
*(If the Pi runs a firewall such as `nftables`/`ufw`, allow inbound TCP port `8080`.)*

### 4. Auto-Start on Boot (Optional `systemd` Service)
Adjust `User` and `WorkingDirectory` in [deploy/fusiongram.service](deploy/fusiongram.service) if your install path differs from `/home/pi/fusiongram`:
```bash
sudo cp deploy/fusiongram.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now fusiongram
```

### 5. CLI Test Script & Unit Tests
```bash
# Run offline unit tests (potatoizer, mock USB protocol, HTTP API)
python3 -m unittest tests/test_fusiongram.py -v

# Live hardware probe (read-only)
./venv/bin/python tests/test_usb_send.py --probe-only

# Live preview only (no RF TX)
./venv/bin/python tests/test_usb_send.py --gen --no-d3

# Live preview + 3.5s settle + C4FM TX trigger
./venv/bin/python tests/test_usb_send.py --gen
```

---

## ESP32-S3 Firmware (PlatformIO / ESP-IDF)

A standalone, low-cost **ESP32-S3-DevKitC-1-N16R8** (`firmware/`) implementation turns a ~\$7 board into a self-contained Wi-Fi SoftAP + USB Host dongle:
- **Core 1:** ESP-IDF native USB-OTG Host (`GPIO19`/`GPIO20`) speaking the verified `26AA:0000` (`0xD1`–`0xD4`, `EP2 OUT`, `EP1 IN`) protocol.
- **Core 0:** Wi-Fi SoftAP (`SSID: FusionGram`, password `fusiongram`) + HTTP server at `http://192.168.4.1` with client-side HTML5 `<canvas>` 320×240 baseline JPEG potatoizer & callsign stamp.

```bash
cd firmware

# Run native host-side Unity tests against the mock FTM-300D USB device
pio test -e native

# Build & flash ESP32-S3-DevKitC-1-N16R8 (via UART USB-C port)
pio run -e esp32-s3-devkitc-1 -t upload
```

See [docs/hardware_interface.md](docs/hardware_interface.md) for the 1-cable Mini-USB wiring (`5V`, `GND`, `GPIO19`, `GPIO20` or USB-C-to-Mini-USB with `IN-OUT` pad bridged).

---

## Hardware & Protocol Research Notes

All protocol and electrical details were derived directly from the unpacked FTM-300D Sub CPU firmware (`FTM-300D_SUB_ver12(ENG).exe`, 4 MB Renesas RX64M `R5F564MLDDFB` @ `0xFFC00000–0xFFFFFFFF`) and the FTM-300DR/DE Technical Supplement (`PANEL-1` schematic, p. 47), then verified on live RF.

See [docs/mh85a11u_protocol.md](docs/mh85a11u_protocol.md) for the complete byte-level specification.

### Key Findings
- **Native USB, Not UART:** The control-head DATA jack (`J2180`, P/N `P1091456`) routes pins 1–5 (`VBUS`, `D-`, `D+`, `NC`, `GND`) directly to the RX64M `USB0` peripheral. *(The separate 2.5 mm `J2300` jack is RS-232 EXT GPS.)*
- **USB Role Reversal:** The **FTM-300D is a USB 2.0 Full-Speed Device** (`VID=0x26AA`, `PID=0x0000`, `bcdDevice=0x0100`, class `0xFF/0x01/0x00`); the **MH-85A11U (or Pi/ESP32) is the USB Host**.
- **Power Pins on `J2180`:**
  - Pin 1 (`VBUS`): 5 V sense input to the radio (driving +5 V onto Pin 1 triggers `VBINT` → `DPRPU` D+ pull-up). Radio VBUS output (`VBUSCONT` / `Q2314`) is OFF by default.
  - Pin 6 (`SW9V`, upper row — not touched by a standard 5-pin USB plug): switched 9 V power output from the radio used by the physical MH-85A11U.
- **Endpoints & Vendor Requests:**
  - `EP2 OUT` (`0x02`, Bulk, 64 B): Raw baseline JPEG bytes (`0xFF 0xD8 … 0xFF 0xD9`), no framing/checksums, written to external SRAM `0x070E1000` (hard cap `0x14000` = 81,920 B).
  - `EP1 IN` (`0x81`, Interrupt, 64 B, 25 ms): 3-byte report `[0x01, resolution, quality]`.
  - `0xD4` (CTRL IN, 1 B): Read current JPEG quality (`10` Low / `50` Normal / `90` High).
  - `0xD1` (CTRL OUT, `wValue=len[15:0]`, `wIndex=len[23:16]`): Start JPEG transfer; arms `EP2 OUT` if radio ready and `len < 0x14000`.
  - `0xD2` (CTRL OUT): End JPEG transfer; triggers LCD Save/Send preview & SD save.
  - `0xD3` (CTRL OUT, `wValue=1` → hold 300 ms → `wValue=0`): Emulates the MH-85A11U Image Transfer (TX) button, keying C4FM Data FR transmit.
- **DATA0/DATA1 `SQCLR` Quirk:** `SET_CONFIGURATION` (`0x09`) and `0xD1` do not reset `PIPE1`'s data toggle in Yaesu's firmware; only a **USB Bus Reset (`DVST`)** does. Issuing `dev.reset()` before `set_configuration()` avoids silently dropping the first 64 bytes (`FFD8` SOI header) on back-to-back transfers.

---

## Repository Structure

```text
FusionGram/
├── fusiongram/
│   ├── __init__.py
│   ├── __main__.py        # CLI entry point (python3 -m fusiongram)
│   ├── potato.py          # 320x240 baseline JPEG encoder, crop/fit, callsign stamp
│   ├── protocol.py        # Thread-safe MH-85A11U USB Host protocol (PyUSB + mockable transport)
│   └── server.py          # Zero-dependency mobile Web UI & HTTP API
├── deploy/
│   ├── 99-yaesu.rules     # udev rule for 26aa:0000
│   └── fusiongram.service # Optional systemd unit for Raspberry Pi
├── docs/
│   ├── hardware_interface.md # J2180 pinout, Pi Zero W OTG, and future ESP32-S3 SW9V hardware notes
│   └── mh85a11u_protocol.md  # Full byte-level USB protocol & firmware call chain
├── tests/
│   ├── test_fusiongram.py # Offline unit tests (potatoizer, mock USB, HTTP API)
│   └── test_usb_send.py   # Live Linux USB Host probe & JPEG transfer CLI
├── requirements.txt
└── README.md
```

---

## Credits & References

This project builds on prior reverse-engineering, tooling, and documentation by the amateur radio and security research communities:

- **[landaire/porkchop](https://github.com/landaire/porkchop)** & [Reversing Yaesu Firmware Encryption](https://landaire.net/reversing-yaesu-firmware-encryption/) — Yaesu `RES_UPDATE_INFO` PE resource decryption algorithm (adapted locally for the FTM-300D's 4 MB RX64M flash image).
- **[redballoonsecurity/rx-proc-ghidra](https://github.com/redballoonsecurity/rx-proc-ghidra)** — Renesas RXv2/RXv3 SLEIGH processor module for Ghidra used to disassemble and decompile the FTM-300D Sub CPU (`R5F564MLDDFB`) firmware.
- **[Ghidra](https://github.com/NationalSecurityAgency/ghidra)** — Headless disassembly, cross-reference analysis, and decompilation.
- **Yaesu FTM-300DR/DE Technical Supplement** ([radiomanual.info](http://www.radiomanual.info/schemi/YAESU_VU/FTM-300DE_DR_serv_2020.pdf)) — `PANEL-1` schematic (`J2180`, `Q2080`, `SW9V`/`VBUS`/`USB_DP`/`USB_DM`).
- **[RigPix — Yaesu MH-85A11U](https://www.rigpix.com/microphones/yaesu_mh85a11u.htm)** & Yaesu MH-85A11U / FTM-300DR Manuals — QVGA `320×240` baseline JPEG specs, transfer timing, and Shutter / Image Transfer button behavior.
- **[PyUSB](https://github.com/pyusb/pyusb)** & **[Pillow](https://github.com/python-pillow/Pillow)** — USB Host transport and JPEG encoding on Raspberry Pi.
