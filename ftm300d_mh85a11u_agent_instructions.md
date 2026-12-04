# Agent Instructions: Yaesu FTM-300D MH-85A11U Emulator & ESP32-S3 Wireless Bridge

## Objective

Build an ESP32-S3 wireless bridge that lets a phone app transmit **320×240 baseline JPEGs** over **Yaesu C4FM Snapshot (Data FR)** by emulating a physical [Yaesu MH-85A11U](https://www.rigpix.com/microphones/yaesu_mh85a11u.htm) camera microphone on the **8-pin Mini-USB-shaped DATA jack** of the **FTM-300D control head**.

---

## Ground Rules & Constraints

1. **Do not guess protocol bytes, baud rates, or pinouts.** Every UART parameter, framing byte, checksum, and pin assignment must be traced directly to the unpacked FTM-300D Sub CPU binary or the [FTM-300DR/DE Service Manual](http://www.radiomanual.info/schemi/YAESU_VU/FTM-300DE_DR_serv_2020.pdf).
2. **Protect the ESP32-S3 hardware.** ESP32-S3 GPIOs are strictly **3.3 V** (not 5 V tolerant). Verify idle and active line voltages before connecting anything to the radio.
3. **Target image format:** Baseline JPEG (`SOF0` `0xFF 0xC0`), `320×240` (QVGA), bounded by `0xFF 0xD8` (SOI) and `0xFF 0xD9` (EOI), kept compact (under ~20 KB; a physical MH-85A11U takes ~20 s to transfer QVGA per [RigPix](https://www.rigpix.com/microphones/yaesu_mh85a11u.htm)).
4. **Work incrementally by phase.** Complete and document each phase's artifacts before writing final ESP32-S3 protocol code.

---

## Phase 1: Sub CPU Firmware Unpacking & Ghidra Reverse Engineering

### 1.1 Unpack & Identify Architecture
- Obtain the FTM-300D Sub CPU updater (`FTM-300D_SUB_verXXX(ENG).exe`) and decrypt the `RES_UPDATE_INFO` PE resource using [landaire/porkchop](https://github.com/landaire/porkchop).
- Confirm the exact Sub CPU part number on the control-unit schematic in the [FTM-300DR/DE Service Manual](http://www.radiomanual.info/schemi/YAESU_VU/FTM-300DE_DR_serv_2020.pdf).
- Note that the [FTM-300DR/DE Firmware Update Manual](https://manuals.plus/m/bc7681b1363d768f10e225decfc3b242117a3921a0d7c58c4856adfe7a18e0b3) specifies `Renesas USB1653` / `Generic Boot USB Direct`, which indicates a **Renesas RX** MCU (older Yaesu units used Renesas H8SX).
- Load the plaintext binary into Ghidra with [redballoonsecurity/rx-proc-ghidra](https://github.com/redballoonsecurity/rx-proc-ghidra) for Renesas RX, or [aleph-void/Ghidra-Rare](https://github.com/aleph-void/Ghidra-Rare) if the schematic shows an H8S/H8SX MCU.

### 1.2 Align Memory Map & Locate SCI (UART) Peripheral
- Locate the reset/interrupt vector table (on Renesas RX, the reset vector sits at `0xFFFFFFFC` with flash typically mapped at `0xFFE00000`–`0xFFFFFFFF`) and rebase the binary so cross-references resolve cleanly.
- Find all writes to Renesas Serial Communications Interface (`SCI`) registers (`SMR`, `BRR`, `SCR`, `TDR`, `RDR`, `SSR`).
- Record for each active `SCI` channel:
  - Peripheral base address and channel index
  - `BRR` + `CKS` clock divider values (compute exact baud rate from the Sub CPU crystal/PCLK in the service manual)
  - Frame format (data bits, parity, stop bits)

### 1.3 Anchor on Camera & JPEG Handlers
- Search the binary for:
  - JPEG markers: `0xFF 0xD8` (SOI), `0xFF 0xD9` (EOI), `0xFF 0xC0` (SOF0)
  - Resolution/mode constants: `320` (`0x0140`), `240` (`0x00F0`), `160` (`0x00A0`), `120` (`0x0078`)
  - UI/debug strings: `QVGA`, `QQVGA`, `CAMERA`, `SNAPSHOT`, `MH-85`, `JPEG`
- Follow `XREF`s from these constants/strings to the `SCI` TX/RX ring-buffer routines and timer-driven state machine.

### 1.4 Document the Protocol Specification
Produce `docs/mh85a11u_protocol.md` capturing:
- **Presence / Detection:** How the Sub CPU detects the MH-85A11U (serial ping/heartbeat vs. dedicated sense pin on the 8-pin jack).
- **Button Events:** Whether Shutter and Image Transfer button presses (per the [MH-85A11U Manual](https://manuals.plus/m/249f9ccc56d6d5ef0fed61eaaddb0c2e7fd0974de7bf14660d985f316ad99346)) are polled over serial or signaled via GPIO.
- **Configuration Commands:** How the radio sets resolution (`320×240` vs. `160×120`) and compression quality.
- **Data Framing:** Sync/header bytes, command IDs, payload length encoding, chunk/block size, checksum/CRC algorithm, and ACK/NAK + retry/timeout behavior.

---

## Phase 2: Hardware Interface & Electrical Verification

### 2.1 Pinout & Voltage Audit
Cross-reference the 8-pin control-head DATA jack in the [FTM-300DR/DE Service Manual](http://www.radiomanual.info/schemi/YAESU_VU/FTM-300DE_DR_serv_2020.pdf) and verify with a multimeter/logic analyzer before attaching the ESP32-S3:

| Signal | What to Verify | ESP32-S3 Action |
| :--- | :--- | :--- |
| `VCC` | Switched rail voltage (the MH-85A11U is radio-powered per [GigaParts](https://www.gigaparts.com/yaesu-mh-85a11u.html)) | Measure voltage & current limit; do not back-power radio |
| `GND` | Common ground reference | Tie to ESP32-S3 `GND` |
| `TXD` / `RXD` | Idle voltage (`3.3 V` vs. `5 V` vs. RS-232) & polarity | Use `TXS0104E`/BSS138 shifter if `5 V`, or `MAX3232` if RS-232 |
| Sense / Button | Any dedicated `CAM_DET` or trigger GPIO | Match active-high/low and voltage level via shifter/transistor |

### 2.2 RF & ESD Protection
Because the FTM-300D transmits up to **50 W** on VHF/UHF:
- Place **47–100 Ω** series resistors and **TVS/ESD diodes** on every line entering the ESP32-S3.
- Add a **ferrite choke** on the control-head harness and house the ESP32-S3 in a shielded enclosure.

Produce `docs/hardware_interface.md` (and/or a KiCad schematic) mapping every pin on the 8-pin connector to an ESP32-S3 GPIO.

---

## Phase 3: ESP32-S3 Firmware Implementation (ESP-IDF)

Scaffold an **ESP-IDF** project (`firmware/`) with two decoupled FreeRTOS tasks:

1. **Wireless Ingress Task (Core 0 — BLE GATT via NimBLE):**
   - Expose a GATT service with characteristics for:
     - `IMAGE_META` (expected byte length, CRC32, resolution check)
     - `IMAGE_DATA` (chunked write with MTU ~512 bytes)
     - `STATUS` (notify: `READY`, `VALIDATING`, `TRANSFERRING`, `DONE`, `ERROR`)
   - Validate incoming payload: starts with `0xFF 0xD8`, ends with `0xFF 0xD9`, contains `SOF0` (`0xFF 0xC0`) with `320×240` dimensions, and fits in the staging buffer.
2. **MH-85A11U Protocol Emulator Task (Core 1 — Hardware `UART`):**
   - Initialize `uart_driver_install` with RX/TX ring buffers at the exact baud rate and framing recovered in Phase 1.
   - Implement the state machine:
     - `IDLE` -> respond to Sub CPU presence polls / assert `CAM_DET` if required
     - `CONFIG` -> ACK resolution (`320×240`) and compression settings
     - `ARMED / TRIGGER` -> signal snapshot ready when a validated JPEG is staged from BLE
     - `STREAMING` -> send framed JPEG chunks with exact headers, sequence numbers, and checksums; handle ACK/NAK and timeouts cleanly
3. **Bench Verification:**
   - Test against a USB-UART loopback harness + logic analyzer first (verifying exact byte timing and checksums against the Phase 1 spec) before connecting to the FTM-300D control head.

---

## Deliverable Checklist

- [ ] `docs/mh85a11u_protocol.md` — Complete byte-level protocol & state machine from Ghidra
- [ ] `docs/hardware_interface.md` — Verified 8-pin DATA jack pinout, voltage levels, and protection circuit
- [ ] `firmware/` — Compilable ESP-IDF project (NimBLE GATT receiver + JPEG validator + UART protocol emulator)
- [ ] `tests/` — Host-side or loopback test script simulating Sub CPU handshake frames against the ESP32-S3 UART
