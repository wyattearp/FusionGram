# Hardware Interface & Electrical Audit - FTM-300D `J2180` DATA Jack

Verified from the **FTM-300DR/DE Technical Supplement** (`PANEL-1` Circuit Diagram, p. 47) and live hardware testing on Raspberry Pi 5.

---

## 1. Control Head DATA Jack (`J2180`, P/N `P1091456`) Pinout

`J2180` is a **10-pin Mini-USB** receptacle (accepts a standard 5-pin **Mini-B** USB plug on pins 1-5; Yaesu accessory signals on upper row pins 6-11):

| Pin | Net (`PANEL-1`) | Destination on `Q2080` (`R5F564MLDDFB`) | Electrical Notes |
| :--- | :--- | :--- | :--- |
| **1** | `VBUS` | `P16 VBUS` (via `F2180` 0.5 A fuse + `R2186` 18 kΩ / `R2185` 33 kΩ divider → ~3.2 V) & `Q2314`/`Q2315` 5 V supply | **5 V Output + Sense:** `main_init` (`0xFFF1A779`) calls `FUN_fff1c327(1)` which sets `VBUSCONT` HIGH, outputting **+5 V (0.5 A fused via `F2180`)** on Pin 1 by default. Powers the ESP32-S3 directly with no external power supply. |
| **2** | `D-` (`USB-`) | Pin 47 `USB_DM` (via `T2180` choke, `R2189` 22 Ω, `FB2081`, `D2183` UDZS6.8B) | USB 2.0 Full-Speed differential data (3.3 V signaling). |
| **3** | `D+` (`USB+`) | Pin 48 `USB_DP` (via `T2180` choke, `R2188` 22 Ω, `FB2080`, `D2181` UDZS6.8B) | USB 2.0 Full-Speed differential data (1.5 kΩ pull-up enabled by RX64M on `VBUS` attach). |
| **4** | `NC` | Unconnected | Standard USB ID pin (not wired on radio). |
| **5** | `GND` | Ground | Common USB ground reference. |
| **6** | `SW9V` | Switched 9 V rail (via `FB2304`, `D2184` UDZS20B) | **Switched 9 V power output** from the radio (powers physical MH-85A11U). Not touched by a standard 5-pin USB plug. |
| **7-8** | - | Unconnected / Shield | - |
| **9** | `MIC` / `USBPTT` | Analog `USBMIC` + `Q2181` DTA144EE → Pin 65 `P80` (`USBPTT`) | Analog microphone & hardware PTT input (not required for USB Snapshot). |
| **10-11** | `GND` | Ground (via `FB2180`) | Shield / ground. |

*(Note: `J2300` on `PANEL-1` is the separate 4-pin 2.5 mm **EXT GPS** RS-232 jack via `ADM3202ARU`, not the camera interface.)*

---

## 2. Option A: ESP32-S3 USB-OTG Host Dongle *(Live Verified)*

The ESP32-S3 has native USB-OTG Host (`GPIO19` = `D-`, `GPIO20` = `D+`, 3.3 V native USB PHY - no level shifter needed on `D+`/`D-`).

### Power Options
1. **Single-Cable Radio-Powered (Standard 5-pin Mini-USB, Verified Live):**
   - Because the FTM-300D drives **+5 V (0.5 A fused via `F2180`)** onto `J2180` Pin 1 (`VBUS`) by default (`VBUSCONT` ON), a standard 5-pin **USB-C-to-Mini-USB** cable plugged into the `ESP32-S3-DevKitC-1` **`USB`** port powers the ESP32-S3 directly from the radio, enumerates, and transmits C4FM Snapshots with zero external power.
   - Keep the board's **`USB-OTG`** solder jumper **OPEN** so its onboard protection diode feeds 5 V into the 3.3 V LDO without fighting rails.
2. **Optional 10-Pin/11-Pin `SW9V` Tap (for Pin 9 `MIC/USBPTT` or >500 mA):**
   - Tap **`J2180` Pin 6 (`SW9V`, ~9 V)** → 9 V → 5 V buck only if exceeding `F2180`'s 500 mA limit or adding Pin 9 analog voice/APRS TX.

### Flashing vs. Operation Ports (`ESP32-S3-DevKitC-1`)
- **`COM` / `UART` port (USB-to-UART bridge, e.g. CH343):** Use for `esptool` / `pio upload` / [Web Flasher](https://blog.hackerforhire.org/FusionGram/) (auto-resets into ROM bootloader).
- **`USB` port (native ESP32-S3 USB-OTG):** Plug into the FTM-300D `J2180` Mini-USB cable for radio-powered operation. *(Can also flash via `USB` only if you manually hold `BOOT`, tap `RST`, and release `BOOT` to enter ROM bootloader.)*
- **Observed Power Note (Dev 0):** On our test `ESP32-S3-DevKitC-1` board, power-on only succeeded reliably through the native `USB` (OTG) port; do not rely on simultaneous `COM`/`UART` USB power while connected to the radio's `J2180` `VBUS` without isolating power rails.

### Enclosure
- **Temporary off-the-shelf case:** [ESP32-S3 Dev Board Case (44 pins)](https://www.crealitycloud.com/model-detail/esp32-s3-dev-board-case-44-pins?source=3) (verified fit; uses more plastic than necessary - a slimmer FusionGram-specific case is planned).

### RF & ESD Protection (50 W VHF/UHF Environment)
- **ESD/TVS:** Low-capacitance USB ESD array (e.g. `USBLC6-2SC6` or `TPD2E2U06`) directly on `D+`, `D-`, and `VBUS` at the connector.
- **Series damping:** `22 Ω` series resistors on `D+` / `D-` (matching the radio's `R2188`/`R2189`) + common-mode choke on the USB pair.
- **RF immunity:** Snap-on **mix-31 / mix-43 ferrite choke** on the USB harness near the control head and house the dongle in a shielded metal or conductive-lined enclosure.

---

## 3. Option B: Raspberry Pi / Pi Zero W (Zero Custom Wiring)

Uses only pins 1-5 via a standard off-the-shelf data USB cable:
- **Pi 4 / Pi 5:** Standard **USB-A to Mini-USB (Mini-B)** data cable. Use a **stable 5 V wall/car PSU** (under-powered battery supplies can trip USB port over-current).
- **Pi Zero W / Zero 2 W:**
  - `PWR IN` port ← 5 V USB power (car USB / wall / power bank).
  - `USB` (OTG) port → off-the-shelf **Micro-USB OTG adapter** (ID grounded) → standard **USB-A to Mini-USB (Mini-B)** data cable to `J2180`.
  - Host drives +5 V onto Pin 1 (`VBUS`), triggering `VBINT` → `26aa:0000` enumeration.

---

## 4. Future Research: Internal Bluetooth (`BTM770P`) & Sub CPU Patching

> **Status:** Documented for future exploration - **not practical** for a zero-disassembly / low-cost user workflow compared to the external ESP32-S3 USB-OTG dongle.

### Findings from `PANEL-1` (p. 47) & `FTM-300D_SUB_ver12.bin`
- **Sub CPU (`Q2080`, RX64M) OS & Flash:** Bare-metal superloop (`FUN_fff1a8d2`, interrupt-driven via `INTB` @ `0xFFF18F70`) with **480 KB of empty `0xFF` flash** (`120 × 4 KB` blocks). JTAG pads (`TP2082-TP2085`: `TMS`, `TDI`, `TCK`, `TDO`) + `MD`/`RESET` are exposed on the PANEL PCB, and the official USB Boot Mode (`MD=0`) updater performs no cryptographic signature verification.
- **Internal Bluetooth Module (`MD2301`, `BTM770P`):** Mounted on the PANEL Unit, wired to the Sub CPU over UART (`BTTXD`/`BTRXD`/`BTRESET`). Stock firmware only exposes Bluetooth Classic **HFP/HSP** headset audio & AT commands (`SCAN`, `FIND`, `PAIR`, `PINF`, `LINK`, `SCOL=1/0`, `SCOI`, `TXAT`, `RXAT`, `ERAT`, `HELL` @ `0xFFF83F11-0xFFF84040`) - zero SPP or BLE/GATT data paths exist in stock firmware.
- **Potential Zero-Dongle Mod Path (Greenfield):** `BTM770P` (Rayson BTM-770 family) uses a **Qualcomm/CSR8670** dual-mode SoC (Bluetooth 4.0 Classic + BLE) with SPI programming pads exposed on `PANEL-1` (`TP2087-TP2090`). Enabling direct phone-to-radio BLE/SPP image transfer without an external dongle would require:
  1. Reflashing `BTM770P` via CSR SPI using Qualcomm's BlueLab/ADK/PSTOOL to expose a BLE GATT or SPP UART bridge alongside HFP.
  2. Patching `FTM-300D_SUB_ver12.bin` (using free flash + Renesas Flash Programmer) to receive JPEG chunks over `BTTXD`/`BTRXD` into external SRAM `0x070E1000` and invoke `usb_cb_on_d1_start` (`0xFFF1C173`) / `usb_cb_on_d2_done` (`0xFFF1C189`).

---

## 5. Rear Body 10-Pin Mini-DIN `DATA` Jack & Stock PDN Serial Protocol

Trace analysis of `FTM-300D_MAIN_ver14.bin` (Renesas H8SX) revealed that the rear-body **10-pin Mini-DIN `DATA`** connector (separate from the front/body `MIC` jack, so it does **not** replace the microphone) exposes an undocumented **Yaesu PDN (Portable Digital Node) / WIRES-X serial protocol** directly to the `MAIN` CPU alongside analog packet/PTT signals.

### Connector & Off-the-Shelf Cables
Yaesu uses a **non-standard proprietary 10-pin Mini-DIN** layout (standard off-the-shelf 10-pin Mini-DIN plugs do not fit). Compatible Yaesu cables/adapters:
- **`CT-167`:** 10-pin Mini-DIN to bare/flying leads (best for custom ESP32-S3 / MCU harnesses; exposes `TXD`/`RXD`/`RTS`/`CTS` + audio/PTT).
- **`SCU-20` / `SCU-39` / `SCU-58`:** Official Yaesu 10-pin Mini-DIN to USB serial cable (used for PC WIRES-X / PDN).
- **`CT-163`:** 10-pin Mini-DIN to 6-pin Mini-DIN (TNC) + DB-9 serial (`TXD`/`RXD`).
- **`CT-164` *(Incomplete for serial)*:** 10-pin Mini-DIN to 6-pin Mini-DIN only - **omits `TXD`/`RXD`/`RTS`/`CTS`**, so it cannot carry PDN serial frames.

| Pin | Signal | Direction / Role |
|---:|---|---|
| **1** | `PKD` | Packet / AFSK TX audio in |
| **2** | `GND` | Signal ground |
| **3** | `PSK` (`PTT`) | Active-low hardware PTT |
| **4** | `RX 9600` | Unfiltered discriminator RX audio (9600 bps / C4FM) |
| **5** | `RX 1200` | De-emphasized RX audio (1200 bps AFSK) |
| **6** | `PK SQL` | Squelch / busy detect |
| **7** | `TXD` | `MAIN` UART TX (`Radio -> PC/MCU`) |
| **8** | `RXD` | `MAIN` UART RX (`PC/MCU -> Radio`) |
| **9** | `CTS` | UART hardware flow control |
| **10** | `RTS` | UART hardware flow control |

### Undocumented PDN Serial Wire Protocol (`FTM-300D_MAIN_ver14.bin`)
Parsed by `FUN_00063a90` and dispatched by `FUN_000640ac` inside `MAIN` firmware:

```text
0x01  <cmd>  <len4_ascii_hex>  <payload ...>  0x04  <csum2>
```

Verified `FUN_000640ac` command handlers:
- **`'D'` (`FUN_000642bc`):** Toggles PC / PDN data mode (`DAT_ffffaea7 |= 1`).
- **`'F'` (`FUN_000649ce`):** Stages a **60-byte C4FM header + hex payload** into `0x00ff1450` (`DAT_ffffaea7 |= 2`) for direct RF C4FM data/text TX without UI menu/dial simulation.
- **`'S'` (`FUN_00064bba`):** Keys/unkeys PTT (`DAT_ffffaea0 |= 1`); `FUN_000634ea` copies `0x00ff1450 -> 0x00ff0000` (10/20-byte C4FM superframes) for RF transmission.
- **`'G'` (`FUN_00065aa4`) & `'R'` (`FUN_00065d22`):** Stream received C4FM headers and data/text packets out to the host.
- **`'M'` (`FUN_00064fe2`), `'P'` (`FUN_00064c5e`), `'B'`, `'C'`, `'E'`, `'N'`, `'V'`:** Mode/status, unit ID, and auxiliary control/update commands.

### Dual-Cable "Single Dongle" Architecture (Zero Radio Firmware Mods)
Call-graph verification (`FUN_0002c26c` / `FUN_0002ecbc` -> `FUN_0002baf2()`) confirms **raw JPEG Picture Snap TX (`0xD1` + `0xD2` + `0xD3`) is USB-only (`J2180` -> `SUB`)**, while **direct C4FM text/data TX/RX (`'D'`/`'F'`/`'S'` & `'G'`/`'R'`) lives on the rear 10-pin `DATA` UART (`MAIN`)**.

Combining both ports on one ESP32-S3 (or Pi) dongle gives:
- **Head-unit `J2180` Mini-USB:** Stock JPEG Picture Snap TX (`0xD1`/`0xD2`/`0xD3`) + optional `SUB` cave extensions (`0xD5`-`0xD9`).
- **Rear 10-pin `DATA` (`CT-167`):** Stock C4FM text/data TX/RX via PDN serial **without** fragile UI button/dial simulation or patching `MAIN`/`SUB` firmware, plus optional analog audio/PTT for Bluetooth phone audio bridge, SSTV, or 1200 bps AFSK APRS.


