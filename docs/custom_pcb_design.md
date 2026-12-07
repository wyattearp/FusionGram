# Custom Hardware Layout: Radio-Powered "Side-Flag" ESP32-S3 Dongle (unverified)

A cable-less, single-plug PCB that plugs directly into the FTM-300D control head's **`J2180` DATA jack** and stands vertically like a small flag off the side of the control head - powered **100% by the radio**.

> **Verified Power Finding (2026-12-06):** `main_init` (`0xFFF1A779` → `FUN_fff1c327(1)`) turns `VBUSCONT` ON at boot, so the FTM-300D already supplies **+5 V (0.5 A fused via `F2180`) on `J2180` Pin 1 (`VBUS`)**.
>
> **Result:** A Snapshot-only "Side-Flag" PCB needs **only a standard 5-pin Mini-USB Male plug** and a **3.3 V LDO** - no 11-pin `AXJ` plug and no 9 V→5 V buck converter required! *(Keep the 11-pin `AXJ` + `SW9V` path only as an optional upgrade for Pin 9 analog `MIC/USBPTT`.)*

---

## 1. Mechanical Form Factor ("Side-Flag")

- **PCB Size:** ~`20 mm × 38 mm`, **4-layer FR-4** (1.6 mm, solid internal GND plane for 50 W VHF/UHF RF immunity).
- **Orientation:** Right-angle **5-pin Mini-USB Male** plug (`J1`) mounted on the lower-left edge so the PCB rises vertically alongside the control head, leaving clearance for the `EXT GPS` 2.5 mm jack (`J2300`) and keeping the Wi-Fi antenna at the top clear of the radio's metal chassis.

```text
          +----------------------+
          |  [ PCB Wi-Fi ANT ]   |  <-- Copper keep-out zone (top, away from chassis)
          |  +----------------+  |
          |  | ESP32-S3-MINI  |  |  <-- U2: ESP32-S3-MINI-1-N4R2 (15.4 x 20.5 mm)
          |  |  (4MB / 2MB)   |  |
          |  +----------------+  |
          |  [LED]  [BOOT][EN]   |  <-- Status LED + flash/reset buttons (or USB-C)
          |                      |
          |  [U1: 3.3V LDO]      |  <-- AP2112K-3.3 + 220uF bulk cap (Wi-Fi TX bursts)
   +------+                      |
===| J1   |  [U3: USBLC6-2SC6]   |  <-- ESD + 22R series on D+/D- (GPIO19/20)
===|5-pin |  [F1 PTC][D1 TVS]    |  <-- VBUS (Pin 1, 5V from radio) protection
   +------+----------------------+
     ^
     Plugs straight into FTM-300D J2180 (standard 5-pin Mini-B footprint)
```

---

## 2. Electrical Architecture

### Power Tree (`VBUS` 5 V → `3.3 V`)
- **Input (`J1` Pin 1 `VBUS`, +5 V from radio `F2180` 0.5 A):**
  - `F1`: 500 mA resettable PTC polyfuse + `D1`: `SMBJ5.0A` TVS diode + `FB1` ferrite bead (`600 Ω @ 100 MHz`) + `22 µF` X7R decoupling.
- **3.3 V LDO (`U1`, `AP2112K-3.3` or `TLV75533P`, 600 mA):**
  - Steps radio `5.0 V` → `3.3 V` for `U2` (`ESP32-S3-MINI-1-N4R2`).
  - Place a **`220 µF` low-ESR bulk capacitor** on `3.3 V` right next to `U2` so Wi-Fi TX bursts (~300-350 mA) stay well inside `F2180`'s 500 mA budget without browning out `VBUS`.

### USB Data & 50 W RF/ESD Front-End
- `J1` Pin 2 (`D-`) / Pin 3 (`D+`) → **`U3` `USBLC6-2SC6`** (low-cap ESD array) → **`R1`/`R2` `22 Ω` 1%** series damping → `U2` `GPIO19` (`USB_D-`) / `GPIO20` (`USB_D+`).
- `J1` Pin 5 (`GND`) + metal shell → solid inner GND plane.

### Programming / Debug
- **Option A (smallest):** 6-pin pogo/Tag-Connect pads (`3V3`, `GND`, `TX0`, `RX0`, `IO0/BOOT`, `EN`) for factory flashing via USB-UART jig.
- **Option B (field-reflashable via Web Flasher):** Small top/side **USB-C receptacle** wired to a `CH340K` (MSOP-10) on `TX0`/`RX0` with auto-reset transistors + Schottky isolation on `5V` - lets end users reflash from https://blog.hackerforhire.org/FusionGram/.

### Optional Rev-2 Upgrade: Analog TX Audio + PTT (`J2180` Pin 9 `MIC` / `USBPTT`, ~\$0.15 BOM)
Requires swapping `J1` to the **11-pin Honda/HTK `AXJ` male plug** (`J2180` mates with `AXJ436540G-M`, pins 6-11 on the upper row) and routing 2 spare GPIOs to Pin 9:
- **PTT (`GPIO5` → `Q2` `2N7002` + `1 kΩ`):** Open-drain pull-down on Pin 9 (trips `Q2181` → `P80` `USBPTT` without shorting AC mic audio).
- **Audio TX (`GPIO6` PDM/PWM → RC filter + `1 µF` AC cap + `~10:1` divider → Pin 9):** Scales 3.3 Vpp ESP32-S3 PDM/PWM audio down to electret mic level (`USBMIC`) for analog voice, APRS, or SSTV TX.
- **Limitation:** `J2180` has **no RX audio output pin** (MH-85A11U has no speaker), so Pin 9 is **TX-only**.

---

## 3. Estimated BOM (Snapshot-Only Rev 1, JLCPCB PCBA Qty 20-50)

| Ref | Component | Spec / Part | Est. Unit Cost |
| :--- | :--- | :--- | ---: |
| `U2` | MCU Module | `ESP32-S3-MINI-1-N4R2` (4 MB Flash, 2 MB PSRAM) | ~$3.20 |
| `J1` | 5-Pin Mini-USB Male | Right-angle 5P Mini-B male PCB plug | ~$0.35 |
| `U1` | 3.3 V LDO | `AP2112K-3.3TRG1` (600 mA) | ~$0.15 |
| `U3` | USB ESD Array | `USBLC6-2SC6` | ~$0.15 |
| `D1/F1/FB1` | Protection | `SMBJ5.0A`, 500 mA PTC, ferrite bead | ~$0.30 |
| `Passives` | R/C/LED/Buttons | `22 Ω`×2, `220 µF` bulk cap, `22 µF`, LED, `BOOT`/`EN` | ~$0.45 |
| `PCB + PCBA` | 4-layer FR-4 + SMT | ~20×38 mm | ~$2.00 |
| **Total** | | **Radio-powered single-plug FusionGram dongle** | **~$6.60** |
