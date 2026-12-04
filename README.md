# FusionGram

FusionGram celebrates turning a modern smartphone photo into a glorious 320×240 QVGA potato — wirelessly bridged from a phone (BLE) to a Yaesu FTM-300D over C4FM Snapshot by emulating a Yaesu MH-85A11U camera microphone.

---

## Research Notes (Verified from Hardware & Firmware)

### Hardware & Architecture (`FTM-300DR/DE Technical Supplement`, `PANEL-1` p. 47)
- **Sub CPU (`Q2080`, Control Head):** Renesas **RX64M** (`R5F564MLDDFB`), 4 MB flash (`0xFFC00000–0xFFFFFFFF`), `12.000 MHz` crystal (`X2300`), 1 MB external SRAM (`Q2120`, `IS62WV51216EBLL`).
- **Main CPU:** Renesas **H8SX/1668R** (`R5F61668RN50FPV`), 1 MB flash.
- **Control Head DATA Jack (`J2180`, P/N `P1091456`):** **Native USB 2.0 Full-Speed** (not UART).
  - Pins 1–5 (standard USB): `1=VBUS`, `2=D-` (`USB_DM`), `3=D+` (`USB_DP`), `4=NC`, `5=GND`.
  - Upper row (MH-85A11U only): `6=SW9V` (switched 9 V power out), `9=MIC`/`USBPTT` (`P80`), `10–11=GND`.
  - *(Note: `J2300` is the separate RS-232 EXT GPS jack via `ADM3202ARU`, not the camera interface.)*

### USB Role Reversal & Enumeration (Verified in `FTM-300D_SUB_ver12.bin` + Live Hardware)
- **FTM-300D Control Head = USB 2.0 Full-Speed Device** (`USB0_SYSCFG.DCFM = 0`).
- **MH-85A11U / ESP32-S3 = USB Host** (ESP32-S3 native USB-OTG Host on `GPIO19`/`GPIO20`).
- **Attach:** Host asserts `+5 V` on `VBUS` (Pin 1) → RX64M `VBINT` enables `DPRPU` (1.5 kΩ D+ pull-up).
- **Live Linux `dmesg` & Transfer Verification (2026-12-02 / 2026-12-03):**
  ```
  usb 2-2: new full-speed USB device number 3 using xhci_hcd
  usb 2-2: New USB device found, idVendor=26aa, idProduct=0000, bcdDevice= 1.00
  usb 2-2: New USB device strings: Mfr=0, Product=0, SerialNumber=0
  ```
  - Verified on RPi 5 (`dongleberry.local`): `0xD4` → `[90]`, `EP1 IN` → `[1, 0, 90]`.
  - Verified live JPEG injection (`0xD1` → `EP2 OUT` 5,420 B → `0xD2`): FTM-300D displayed the 320×240 JPEG preview (`DE KD8AQS`) with Save/Send prompt.
  - Verified live RF TX trigger (`0xD3(1)` → 300 ms → `0xD3(0)`): FTM-300D keyed up and transmitted the JPEG over C4FM Data FR.
  - Note: Requires stable 5 V USB Host power (Pi 5 on battery tripped USB over-current; wall power was rock-solid).

### Protocol Summary (Full Spec: [docs/mh85a11u_protocol.md](docs/mh85a11u_protocol.md))
- **Descriptors (`ROM 0xFFF193A7` → `RAM 0x0000B242`):** `VID=0x26AA`, `PID=0x0000`, `bcdDevice=0x0100`, class `0xFF/0x01/0x00`.
- **Endpoints:**
  - `EP2 OUT` (`0x02`, Bulk, 64 B): Raw baseline JPEG bytes (`0xFF 0xD8 ... 0xFF 0xD9`) — no extra framing or checksums; copied straight into external SRAM `0x070E1000` (hard cap `0x14000` = 81,920 B).
  - `EP1 IN` (`0x81`, Interrupt, 64 B, 25 ms): 3-byte report `[0x01, resolution, quality]`.
- **Vendor EP0 Control Requests (`FUN_fff5653a`):**
  - `0xD4` (IN, 1 B): Read current JPEG quality (`10`=Low, `50`=Normal, `90`=High).
  - `0xD3` (OUT, `wValue=0|1`): Camera shutter / active flag (`DAT_0000b442` → Panel→Main status bit).
  - `0xD1` (OUT, `wValue=len[15:0]`, `wIndex=len[23:16]`): Start JPEG transfer; arms `EP2 OUT` if radio ready (`DAT_0000b203 == 1`) and `len < 0x14000`, else STALLs.
  - `0xD2` (OUT): End JPEG transfer; triggers UI refresh & Main CPU save/TX.

---

## Project Files
- [docs/mh85a11u_protocol.md](docs/mh85a11u_protocol.md) — Byte-level USB protocol & firmware call chain
- [tests/test_usb_send.py](tests/test_usb_send.py) — Live Linux USB Host probe & JPEG transfer test script
- [ftm300d_mh85a11u_agent_instructions.md](ftm300d_mh85a11u_agent_instructions.md) — Phased project plan
