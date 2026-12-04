# Hardware Interface & Electrical Audit — FTM-300D `J2180` DATA Jack

Verified from the **FTM-300DR/DE Technical Supplement** (`PANEL-1` Circuit Diagram, p. 47) and live hardware testing on Raspberry Pi 5.

---

## 1. Control Head DATA Jack (`J2180`, P/N `P1091456`) Pinout

`J2180` is a **10-pin Mini-USB** receptacle (accepts a standard 5-pin **Mini-B** USB plug on pins 1–5; Yaesu accessory signals on upper row pins 6–11):

| Pin | Net (`PANEL-1`) | Destination on `Q2080` (`R5F564MLDDFB`) | Electrical Notes |
| :--- | :--- | :--- | :--- |
| **1** | `VBUS` | `P16 VBUS` (via `F2180` 0.5 A fuse + `R2186` 18 kΩ / `R2185` 33 kΩ divider → ~3.2 V at 5 V) | **Sense input** for USB attach (`VBINT` → `DPRPU`). Radio 5 V output (`Q2314`/`Q2315`, `VBUSCONT` `P14`) is **OFF by default** in normal operation. |
| **2** | `D-` (`USB-`) | Pin 47 `USB_DM` (via `T2180` choke, `R2189` 22 Ω, `FB2081`, `D2183` UDZS6.8B) | USB 2.0 Full-Speed differential data (3.3 V signaling). |
| **3** | `D+` (`USB+`) | Pin 48 `USB_DP` (via `T2180` choke, `R2188` 22 Ω, `FB2080`, `D2181` UDZS6.8B) | USB 2.0 Full-Speed differential data (1.5 kΩ pull-up enabled by RX64M on `VBUS` attach). |
| **4** | `NC` | Unconnected | Standard USB ID pin (not wired on radio). |
| **5** | `GND` | Ground | Common USB ground reference. |
| **6** | `SW9V` | Switched 9 V rail (via `FB2304`, `D2184` UDZS20B) | **Switched 9 V power output** from the radio (powers physical MH-85A11U). Not touched by a standard 5-pin USB plug. |
| **7–8** | — | Unconnected / Shield | — |
| **9** | `MIC` / `USBPTT` | Analog `USBMIC` + `Q2181` DTA144EE → Pin 65 `P80` (`USBPTT`) | Analog microphone & hardware PTT input (not required for USB Snapshot). |
| **10–11** | `GND` | Ground (via `FB2180`) | Shield / ground. |

*(Note: `J2300` on `PANEL-1` is the separate 4-pin 2.5 mm **EXT GPS** RS-232 jack via `ADM3202ARU`, not the camera interface.)*

---

## 2. Option A: Raspberry Pi / Pi Zero W (Zero Custom Wiring)

Uses only pins 1–5 via a standard off-the-shelf data USB cable:
- **Pi 4 / Pi 5:** Standard **USB-A to Mini-USB (Mini-B)** data cable. Use a **stable 5 V wall/car PSU** (under-powered battery supplies can trip USB port over-current).
- **Pi Zero W / Zero 2 W:**
  - `PWR IN` port ← 5 V USB power (car USB / wall / power bank).
  - `USB` (OTG) port → off-the-shelf **Micro-USB OTG adapter** (ID grounded) → standard **USB-A to Mini-USB (Mini-B)** data cable to `J2180`.
  - Host drives +5 V onto Pin 1 (`VBUS`), triggering `VBINT` → `26aa:0000` enumeration.

---

## 3. Option B: Future Custom ESP32-S3 USB-OTG Host Dongle

The ESP32-S3 has native USB-OTG Host (`GPIO19` = `D-`, `GPIO20` = `D+`, 3.3 V native USB PHY — no level shifter needed on `D+`/`D-`).

### Power Options
1. **External 5 V (Standard 5-pin USB plug):** Feed 5 V from USB-C power into the ESP32-S3 board's 5 V rail and out to `J2180` Pin 1 (`VBUS`) through a current-limited load switch (e.g. `AP2552` / `TPS2051`, 500 mA limit) + Schottky reverse-blocking diode.
2. **Single-Cable Radio-Powered (10-pin plug, like MH-85A11U):**
   - Tap **`J2180` Pin 6 (`SW9V`)** → compact synchronous buck converter (9 V → 5 V @ ≥500 mA, e.g. `TPS562201` or `MP1584`).
   - 5 V rail powers the ESP32-S3 (via its 3.3 V LDO) **and** feeds `J2180` Pin 1 (`VBUS`) through a 1 kΩ resistor or Schottky diode + 500 mA polyfuse so the RX64M senses `VBUS` without back-powering risk.
   - **Measure `SW9V` open-circuit voltage and current limit** on the radio with a multimeter before finalizing the buck regulator.

### RF & ESD Protection (50 W VHF/UHF Environment)
- **ESD/TVS:** Low-capacitance USB ESD array (e.g. `USBLC6-2SC6` or `TPD2E2U06`) directly on `D+`, `D-`, and `VBUS` at the connector.
- **Series damping:** `22 Ω` series resistors on `D+` / `D-` (matching the radio's `R2188`/`R2189`) + common-mode choke on the USB pair.
- **RF immunity:** Snap-on **mix-31 / mix-43 ferrite choke** on the USB harness near the control head and house the dongle in a shielded metal or conductive-lined enclosure.

---

## 4. Future Research: Internal Bluetooth (`BTM770P`) & Sub CPU Patching

> **Status:** Documented for future exploration — **not practical** for a zero-disassembly / low-cost user workflow compared to the external ESP32-S3 USB-OTG dongle.

### Findings from `PANEL-1` (p. 47) & `FTM-300D_SUB_ver12.bin`
- **Sub CPU (`Q2080`, RX64M) OS & Flash:** Bare-metal superloop (`FUN_fff1a8d2`, interrupt-driven via `INTB` @ `0xFFF18F70`) with **480 KB of empty `0xFF` flash** (`120 × 4 KB` blocks). JTAG pads (`TP2082–TP2085`: `TMS`, `TDI`, `TCK`, `TDO`) + `MD`/`RESET` are exposed on the PANEL PCB, and the official USB Boot Mode (`MD=0`) updater performs no cryptographic signature verification.
- **Internal Bluetooth Module (`MD2301`, `BTM770P`):** Mounted on the PANEL Unit, wired to the Sub CPU over UART (`BTTXD`/`BTRXD`/`BTRESET`). Stock firmware only exposes Bluetooth Classic **HFP/HSP** headset audio & AT commands (`SCAN`, `FIND`, `PAIR`, `PINF`, `LINK`, `SCOL=1/0`, `SCOI`, `TXAT`, `RXAT`, `ERAT`, `HELL` @ `0xFFF83F11–0xFFF84040`) — zero SPP or BLE/GATT data paths exist in stock firmware.
- **Potential Zero-Dongle Mod Path (Greenfield):** `BTM770P` (Rayson BTM-770 family) uses a **Qualcomm/CSR8670** dual-mode SoC (Bluetooth 4.0 Classic + BLE) with SPI programming pads exposed on `PANEL-1` (`TP2087–TP2090`). Enabling direct phone-to-radio BLE/SPP image transfer without an external dongle would require:
  1. Reflashing `BTM770P` via CSR SPI using Qualcomm's BlueLab/ADK/PSTOOL to expose a BLE GATT or SPP UART bridge alongside HFP.
  2. Patching `FTM-300D_SUB_ver12.bin` (using free flash + Renesas Flash Programmer) to receive JPEG chunks over `BTTXD`/`BTRXD` into external SRAM `0x070E1000` and invoke `usb_cb_on_d1_start` (`0xFFF1C173`) / `usb_cb_on_d2_done` (`0xFFF1C189`).

