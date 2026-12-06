# Custom Hardware Layout: Radio-Powered "Side-Flag" ESP32-S3 Dongle

A cable-less, single-plug PCB that plugs directly into the FTM-300D control head's **10-pin Mini-USB DATA jack (`J2180`)**, draws power from **`SW9V` (Pin 6)**, and stands vertically like a small flag off the side of the control head.

> **Pre-Fab Bench Requirement:** Before ordering PCBs, measure `J2180` Pin 6 (`SW9V`) open-circuit voltage and safe current draw (target ≥ 250 mA @ 9 V) on a live FTM-300D.

---

## 1. Mechanical Form Factor ("Side-Flag")

- **PCB Size:** ~`22 mm × 42 mm`, **4-layer FR-4** (1.6 mm, solid internal GND plane for 50 W VHF/UHF RF immunity).
- **Orientation:** Right-angle **10-pin Mini-USB Male** connector (`J1`) mounted on the lower-left edge so the PCB rises vertically alongside the control head, leaving clearance for the adjacent `EXT GPS` 2.5 mm jack (`J2300`) and keeping the Wi-Fi antenna at the top clear of the radio's metal chassis.

```text
          +----------------------+
          |  [ PCB Wi-Fi ANT ]   |  <-- Copper keep-out zone (top, away from chassis)
          |  +----------------+  |
          |  | ESP32-S3-MINI  |  |  <-- U3: ESP32-S3-MINI-1-N4R2 (15.4 x 20.5 mm)
          |  |  (4MB / 2MB)   |  |
          |  +----------------+  |
          |  [LED]  [BOOT][EN]   |  <-- Status LED + recessed flash/reset buttons
          |                      |
          |  [U2: 3.3V LDO]      |  <-- AP2112K-3.3 + 100uF bulk cap (Wi-Fi TX bursts)
          |  [U1: 9V->5V Buck]   |  <-- TPS562201 + 4.7uH shielded inductor
   +------+                      |
===| J1   |  [U4: USBLC6-2SC6]   |  <-- ESD + 22R series on D+/D- (GPIO19/20)
===|10-pin|  [F1 PTC][D1 TVS]    |  <-- SW9V (Pin 6) input protection
   +------+----------------------+
     ^
     Plugs straight into FTM-300D J2180 (no cable)
```

---

## 2. Electrical Architecture (Reference-Design Based)

### Power Tree (`SW9V` → `5.0 V` → `3.3 V` + Gated `VBUS`)
1. **Input (`J1` Pin 6 `SW9V`, ~9 V):**
   - `F1`: 500 mA resettable PTC polyfuse
   - `D1`: `SMBJ15A` TVS diode (clamps automotive/RF transients)
   - `FB1`: Ferrite bead (600 Ω @ 100 MHz) + `10 µF` / `100 nF` X7R decoupling
2. **Buck Regulator (`U1`, TI `TPS562201`, SOT-23-6):**
   - `4.5–17 V` in → **`5.0 V` out** (~90% efficiency, `4.7 µH` shielded inductor `L1`).
   - At `350 mA` peak ESP32-S3 Wi-Fi TX (`1.15 W` @ 3.3 V), `SW9V` draw is only **~145 mA @ 9 V** (smoothed by a `100 µF` low-ESR cap on 3.3 V).
3. **3.3 V Rail (`U2`, `AP2112K-3.3` or `TLV75533P`, 600 mA LDO):**
   - Supplies `U3` (`ESP32-S3-MINI-1-N4R2`).
4. **Radio `VBUS` Attach Sense (`J1` Pin 1 `VBUS`):**
   - Driven from the `5.0 V` buck rail via a P-channel MOSFET (`Q1`, `AO3401A`) controlled by an ESP32-S3 GPIO (`GPIO4`, active-low `VBUS_EN`) + `100 Ω` series resistor / `BAT54` Schottky diode.
   - **Why gate `VBUS`?** Lets the ESP32-S3 cleanly power-cycle `VBUS` to force a fresh `VBINT` + USB bus reset (`SQCLR`) on the FTM-300D without physically unplugging the dongle, and prevents back-feeding if `J2180`'s `VBUSCONT` is ever enabled.

### USB Data & 50 W RF/ESD Front-End
- `J1` Pin 2 (`D-`) / Pin 3 (`D+`) → **`U4` `USBLC6-2SC6`** (low-cap ESD array) → **`R1`/`R2` `22 Ω` 1%** series damping → `U3` `GPIO19` (`USB_D-`) / `GPIO20` (`USB_D+`).
- `J1` Pin 5 & 10 (`GND`) + metal shell → solid inner GND plane (shell tied via `1 MΩ // 4.7 nF` or direct star ground at connector).

### Optional Analog TX Audio + PTT (`J1` Pin 9 `MIC` / `USBPTT`, ~\$0.15 BOM)
Since the 10-pin plug already exposes Pin 9, adding 2 spare ESP32-S3 GPIOs + a handful of passives unlocks **analog voice, APRS, and SSTV TX** alongside C4FM Snapshot:
- **PTT (`GPIO5` → `Q2` `2N7002` + `1 kΩ`):** Open-drain pull-down on Pin 9 (trips `Q2181` → `P80` `USBPTT` without shorting AC mic audio).
- **Audio TX (`GPIO6` PDM/PWM → RC filter + `1 µF` AC cap + `~10:1` divider → Pin 9):** Scales 3.3 Vpp ESP32-S3 PDM/PWM audio down to electret mic level (`USBMIC`).
- **Limitation:** `J2180` has **no RX audio output pin** (MH-85A11U has no speaker), so Pin 9 is **TX-only**.

### Programming / Debug
- **Option A (smallest):** 6-pin pogo/Tag-Connect pads (`3V3`, `GND`, `TX0`, `RX0`, `IO0/BOOT`, `EN`) for factory flashing via USB-UART jig.
- **Option B (field-reflashable via Web Flasher):** Small top/side **USB-C receptacle** wired to a `CH340K` (tiny MSOP-10) on `TX0`/`RX0` with auto-reset transistors — lets end users reflash from https://blog.hackerforhire.org/FusionGram/ with zero extra hardware.

---

## 3. Estimated BOM (JLCPCB PCBA, Qty 20–50)

| Ref | Component | Spec / Part | Est. Unit Cost |
| :--- | :--- | :--- | ---: |
| `U3` | MCU Module | `ESP32-S3-MINI-1-N4R2` (4 MB Flash, 2 MB PSRAM) | ~$3.20 |
| `J1` | 10-Pin Mini-USB Male | Right-angle 10P Mini-B male plug (GoPro/Yaesu style) | ~$1.20 |
| `U1` | 9 V → 5 V Buck | TI `TPS562201DDCR` + `4.7 µH` shielded inductor | ~$0.75 |
| `U2` | 3.3 V LDO | `AP2112K-3.3TRG1` (600 mA) | ~$0.15 |
| `U4` | USB ESD Array | `USBLC6-2SC6` | ~$0.15 |
| `Q1/D1/F1` | Protection & VBUS Gate | `AO3401A`, `SMBJ15A`, 500 mA PTC, `BAT54`, `FB1` | ~$0.60 |
| `Passives` | R/C/LED/Buttons | 0603/0402 Rs, Cs (`100 µF` bulk), `WS2812`/LED, `BOOT`/`EN` | ~$0.60 |
| `PCB + PCBA` | 4-layer FR-4 + SMT | ~22×42 mm + optional 3D-printed / shielded snap shell | ~$2.50 |
| **Total** | | **Radio-powered single-plug FusionGram dongle** | **~$9.15** |
