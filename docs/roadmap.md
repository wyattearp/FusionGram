# FusionGram Roadmap

This document tracks the post-Mark 1 roadmap across hardware, `SUB` (`Q2080` RX64M) firmware extensions, and optional analog `DATA` add-ons.

---

## Mark 1.5: Hardware & Stock-Radio Features (No Radio Firmware Mods)
- [ ] **Slimmer FusionGram Case:** Design a compact, project-specific 3D-printed enclosure (potato motif) to replace the bulky off-the-shelf 44-pin DevKitC-1 case.
- [ ] **Custom "Side-Flag" PCB:** Cable-less single-plug ESP32-S3 dongle ([custom_pcb_design.md](custom_pcb_design.md)).
- [ ] **JPEG Polyglot / MPF Test:** Append a `640x480` JPEG or UTF-8 text/JSON trailer after `0xFF 0xD9` (inside the `79 KB` SRAM cap) to test whether the FTM-300D transmits all `0xD1` bytes verbatim over C4FM Data FR.
- [ ] **UI Text / Telemetry / QR Cards:** Render text messages, QTH/telemetry, or QR codes onto the `320x240` JPEG canvas in `ui/`.

---

## Mark 2A: `SUB` `0xD5` Hook & RX64M USB Boot Mode Flasher *(In Progress on `feat/sub-usb-0xd5-hook`)*
- [x] **`SUB` `0xD5` USB Hook (`"FG01"`):** 1-branch patch at `0xFFF56788` -> `0xFFF8A000` (inside the `471 KB` `0xFF` flash cave `0xFFF89FC2-0xFFFFFF9F`), verified in `qemu-system-rx` ([sub_patcher.py](../tools/sub_patcher.py), [test_sub_qemu.py](../tools/test_sub_qemu.py)) and repacked into `FTM-300D_SUB_ver12_patched.exe` ([repack_sub_exe.py](../tools/repack_sub_exe.py)).
- [x] **ESP32-S3 `0xD5` Probe & Status LED:** Probes `0xD5` on attach (`mh85_core`), drives WS2812 RGB LED ([status_led.c](../firmware/src/status_led.c): amber offline, green stock, blue `"FG01"`), and exposes `fg_ext` in `/api/status`.
- [x] **16 MB Flash Partition Layout & UI Dropdowns:** `fw_stock` (`0x190000`, 4 MB) + `fw_patched` (`0x590000`, 4 MB) in [partitions_16mb.csv](../firmware/partitions_16mb.csv), plus collapsible **Text Messaging** (placeholder) and **SUB Firmware** dropdowns in [ui/index.html](../ui/index.html).
- [x] **RX64M USB Boot Mode (`045B:0025`) Flasher:** Implemented in Python ([rx64m_usb_flasher.py](../tools/rx64m_usb_flasher.py), [server.py](../fusiongram/server.py)) and ESP32-S3 C ([rx64m_boot.c](../firmware/lib/mh85_core/rx64m_boot.c), [usb_host_yaesu.c](../firmware/src/usb_host_yaesu.c)), mock-tested (`15/15` Python, `7/7` Unity).
- [ ] **Live Hardware Verification:** Verified `045B:0025` USB Boot Mode flashing and live `"FG01"` (`0xD5`) / `"pwning.io version by KD8AQS"` (`0xD8`) / `MEM_POKE` (`0xD9`) on `dongleberry`; ESP32-S3 Device 0 live verification pending UI re-flash.

---

## Mark 2B: `SUB`-Only Firmware Expansions (`0xD6`+ USB Commands, `471 KB` Cave)
All features below run inside `SUB` (`Q2080` RX64M) over the existing 5-pin `J2180` USB cable without modifying `MAIN`:
- [ ] **GM & WIRES-X Text Messaging (`0xD6` - `LOG MSG` Slot 10):** Write the message to `QSOMSG.dat` / `QSOMSGDIR.dat` / `QSOMSGFAT.dat` / `QSOMNG.dat` in `LOG MSG` slot 10 (leaving slots 1-9 untouched) and trigger `MAIN` to transmit it, wired up to the **Text Messaging** UI dropdown (`ALL`, callsign, GM group, WIRES-X node).
- [ ] **Direct Text Send Without Saving (`0xD6` Follow-Up):** Once `LOG MSG` slot 10 works reliably, trace `MAIN`/`SUB`'s direct unsaved message transmit path so messages can be sent without writing to a `LOG MSG` slot.
- [ ] **APRS RX/TX Messaging & Live Popup Capture:** Tap `SUB`'s live APRS popup/RX display buffer (capturing packets even when `MAIN`'s `RANGE` filter excludes them from `STATION LIST`) + Panel-to-Main APRS message TX.
- [ ] **2-Way Photo RX (`PHOTO/` Readback):** Stage received `PHOTO/MFA35s*.jpg` and `QSOPCTDIR.dat` metadata from `I:\` into SRAM and stream back over `USB0` for full 2-way *Share Pictures* parity.
- [ ] **On-Radio `QSOLOG/` Scan & Repair:** Trigger `qso_inspect` / `qso_repair`-style integrity checks (`QSOMNG.dat`, `QSOPCTFAT.dat`, `QSOPCTDIR.dat`, `PHOTO/`) from `SUB`'s superloop (`FUN_fff1a8d2`) over USB without removing the microSD card.
- [ ] **Internal Bluetooth (`BTM770P` / CSR8670):** Reflash `BTM770P` (`TP2087-TP2090`) for BLE/SPP + `SUB` UART bridge for zero-dongle phone operation ([hardware_interface.md](hardware_interface.md)).
- [x] **Custom `SUB` Version String (`0xD8`) & Live Memory Peek/Poke (`0xD7`/`0xD9`):** Added `0xD8` (`"pwning.io version by KD8AQS"`), `0xD7` (`MEM_PEEK`), and `0xD9` (`MEM_POKE` -> `POK1`/`ERR1`) in the `0xFFF8A000` cave and verified live on `dongleberry`.

---

## Mark 3: Dual-Cable Rear 10-Pin `DATA` Add-Ons (`CT-167` / `SCU-20` / `CT-163`)
Connects to the rear-body 10-pin Mini-DIN `DATA` jack (`TXD`/`RXD`/`RTS`/`CTS` + analog audio & `PSK` PTT; separate from `MIC` jack - see [hardware_interface.md](hardware_interface.md#5-rear-body-10-pin-mini-din-data-jack--stock-pdn-serial-protocol)):
- [ ] **Stock Dual-Cable C4FM Text/Data TX & RX (Zero Radio Mods):** Combine head-unit `J2180` USB (stock JPEG Picture Snap `0xD1`/`0xD2`/`0xD3`) with rear 10-pin `DATA` PDN serial (`0x01 <cmd> <len4> <payload> 0x04 <csum2>`: `'D'` mode, `'F'` 60 B header + payload stage, `'S'` PTT, `'G'`/`'R'` RX stream) on a single ESP32-S3 dongle without patching `MAIN` or `SUB`.
- [ ] **Bluetooth Phone Audio & PTT Bridge:** Route phone Bluetooth audio/PTT over the rear `DATA` `PKD` / `RX 1200` / `PSK` pins without replacing the radio's microphone.
- [ ] **ESP32-S3 SSTV:** Synthesize/decode Martin M1/M2, Scottie, and Robot36 over I2S/PDM + RC filter + PTT.
- [ ] **ESP32-S3 1200 bps AFSK KISS TNC:** Full unfiltered AX.25 / APRS exposed over Wi-Fi TCP (`:8001`).
- [x] **FTM-510D Firmware Protocol Check:** Decoded `FTM-510D_USA_MA2_V0110_CN.zip` (`.SFL` stream-cipher S-records): `FTM-510D_SUB_V0110.bin` still contains the `26AA:0000` `MH-85A11U` USB descriptor (`0xFFF03B84`) and `0xD1`/`0xD2`/`0xD3` handler (`0xFFF38BD8`) alongside rear 10-pin `DATA` WIRES-X PDN.

---

## Mark 4: Custom Hardware (<$50 Target)
- [ ] **Integrated Dual-Port PCB & Enclosure:** Consolidate the Mark 3 ESP32-S3 DevKitC-1 + `CT-167` 10-pin Mini-DIN + `J2180` USB-OTG wiring (plus any required UART level shifting and audio/PTT isolation) into a single custom hardware unit under a $50 BOM target.
