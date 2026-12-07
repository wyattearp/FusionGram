# Yaesu FTM-300D ↔ MH-85A11U Protocol Specification

Derived directly from `FTM-300D_SUB_ver12(ENG).exe` (unpacked 4 MB Renesas RX64M `R5F564MLDDFB` firmware, mapped `0xFFC00000-0xFFFFFFFF`) and the FTM-300DR/DE Technical Supplement (`PANEL-1` schematic, p. 47).

---

## 1. Architecture & USB Role Reversal

Contrary to older serial camera mics, the FTM-300D control-head DATA jack (`J2180`, P/N `P1091456`) uses **native USB 2.0 Full-Speed** on the RX64M `USB0` peripheral (`0x000A0000`) - **not UART**.

| Device | USB Role | Controller / Notes |
| :--- | :--- | :--- |
| **FTM-300D Control Head (Sub CPU)** | **USB Device** (`DCFM = 0`) | Renesas RX64M `USB0`, `12.000 MHz` crystal (`X2300`) |
| **MH-85A11U (or ESP32-S3 Emulator)** | **USB Host** | Drives `VBUS` (+5 V) to trigger attach; initiates all transfers |

### Presence / Detection (`VBUS` Attach)
- `FUN_fff56129` (`0xFFF56129`) initializes `USB0` in Function (Device) mode (`SYSCFG.DCFM = 0`, `SYSCFG.DPRPU = 0`) with `VBSE` enabled (`INTENB0 = 0xBB00`).
- When the Host drives **+5 V onto `J2180` Pin 1 (`VBUS`)**, `USB0_INTSTS0.VBINT` (`0x8000`) fires in `usb_isr_90` (`0xFFF55FD9`) / `usb_isr_146` (`0xFFF56046`), calling `FUN_fff563a0` (`0xFFF563A0`) which sets `USB0_SYSCFG.DPRPU = 1` (1.5 kΩ D+ pull-up).
- The Host then performs standard USB Full-Speed reset and enumeration.

---

## 2. USB Descriptors (`ROM 0xFFF193A7` → `RAM 0x0000B242`)

Served by `FUN_fff5689d` (`0xFFF5689D`) on `GET_DESCRIPTOR` (`bRequest = 0x06`):

### Device Descriptor (18 bytes)
```
12 01 00 02 ff 01 00 40 aa 26 00 00 00 01 00 00 00 01
```
| Field | Value | Meaning |
| :--- | :--- | :--- |
| `bcdUSB` | `0x0200` | USB 2.0 Full-Speed |
| `bDeviceClass / SubClass / Protocol` | `0xFF / 0x01 / 0x00` | Vendor-specific |
| `bMaxPacketSize0` | `64` (`0x40`) | EP0 max packet |
| `idVendor` | `0x26AA` | Yaesu Musen Co., Ltd. |
| `idProduct` | `0x0000` | FTM-300D Camera Interface |
| `bcdDevice` | `0x0100` | v1.00 |
| `bNumConfigurations` | `1` | |

### Configuration, Interface & Endpoint Descriptors (32 bytes total)
```
Config    (9B): 09 02 20 00 01 01 00 c0 fa
Interface (9B): 09 04 00 00 02 ff 01 ff 00
EP2 OUT   (7B): 07 05 02 02 40 00 00
EP1 IN    (7B): 07 05 81 03 40 00 19
```

| Endpoint | Address | Direction | Transfer Type | Max Packet | Interval | RX64M Pipe / FIFO | Purpose |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **EP0** | `0x00` | Control | Control | 64 B | - | `DCP` / `CFIFO` | Enumeration & vendor commands (`0xD1`-`0xD4`) |
| **EP2 OUT** | `0x02` | Host → Radio | **Bulk** | 64 B | - | `PIPE1` / `D0FIFO` | Raw JPEG byte stream into external SRAM (`0x070E1000`) |
| **EP1 IN** | `0x81` | Radio → Host | **Interrupt** | 64 B | 25 ms | `PIPE6` / `D1FIFO` | 3-byte radio config/status report |

---

## 3. Interrupt IN Report (`EP1 IN`, `0x81`)

Populated by `FUN_fff564e6` (`0xFFF564E6`) on `SET_CONFIGURATION` (`0x09`) and subsequent `BRDY`/`NRDY` polls:

| Byte | RAM Symbol | Values | Meaning |
| :--- | :--- | :--- | :--- |
| `0` | constant | `0x01` | Report ID |
| `1` | `DAT_0000b204` | `0` or `1` | Resolution flag (`(cfg & 0x04) >> 2`, QQVGA `160×120` vs. QVGA `320×240`) |
| `2` | `DAT_0000b205` | `10` (`0x0A`), `50` (`0x32`), `90` (`0x5A`) | JPEG quality (Low / Normal / High; default `0x5A` = 90) |

Updated from Main CPU status byte `DAT_0000bd9d` via `FUN_fff56a2a` (`0xFFF56A2A`):
- `bits [1:0]`: `0`/`3` → quality `10`, `1` → quality `50`, `2` → quality `90` (clamped `1..100` in `FUN_fff56a77`)
- `bit 2`: resolution (`DAT_0000b204`)
- `bit 6` (`0x40`): snapshot-ready gate (`DAT_0000b203 = 1` when radio permits incoming image)

---

## 4. Vendor Control Requests (`EP0`, `FUN_fff5653a` @ `0xFFF5653A`)

The FTM-300D dispatches solely on `bRequest` (ignoring `bmRequestType` vendor bits, though standard host transfers should use `0x40` for Host→Device OUT and `0xC0` for Device→Host IN):

| `bRequest` | Direction (`bmRequestType`) | `wValue` | `wIndex` | `wLength` | Behavior in FTM-300D Sub CPU |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`0xD4`** | IN (`0xC0`) | `0` | `0` | `1` | Returns 1 byte: `DAT_0000b205` (current JPEG quality, default `0x5A`). |
| **`0xD3`** | OUT (`0x40`) | `0` or `1` | `0` | `0` | Stores `DAT_0000b442 = wValue`. `FUN_fff56b3e` returns `1` when non-zero, setting bit 1 (`0x02`) of Panel→Main status byte `DAT_00000032` (shutter / camera busy-trigger signal). |
| **`0xD1`** | OUT (`0x40`) | `len[15:0]` | `len[23:16]` | `0` | **Start JPEG Transfer.** 24-bit byte length `len = wValue | ((wIndex & 0xFF) << 16)`.<br>• If `DAT_0000b203 != 1`: **STALLs** EP0 and EP2.<br>• If `len >= 0x14000` (81,920 B): **STALLs** EP2, sets `DAT_000573cc = 0`.<br>• Otherwise: resets buffer pointer `DAT_000573d4 = 0x070E1000`, stores `DAT_000573d0 = len`, sets `DAT_000573cc = 1`, arms `PIPE1` (EP2 OUT), invokes `usb_cb_d1` (`0xFFF1C173` → `DAT_0000bec8 = len`, `DAT_000002b5 = 0`). |
| **`0xD2`** | OUT (`0x40`) | `0` | `0` | `0` | **End JPEG Transfer.** Sets `DAT_000573cc = 2`, stops/STALLs `PIPE1`, sets `DAT_0000b206 = 1` (UI refresh via `FUN_fff65097`), invokes `usb_cb_d2` (`0xFFF1C189` → `DAT_000002b5 = 1`, notifying Main CPU that transfer is complete). |

---

## 5. Bulk Image Transfer (`EP2 OUT`, `0x02`, `FUN_fff563f7` @ `0xFFF563F7`)

- **Framing:** **None.** Raw baseline JPEG bytes (`0xFF 0xD8 ... 0xFF 0xD9`) are streamed directly in ≤64-byte USB Bulk OUT packets.
- **Buffer:** External 1 MB SRAM (`Q2120`, `IS62WV51216EBLL`) at `0x070E1000`, hard cap **`0x14000` bytes (81,920 bytes)**.
- **Checksums / ACKs:** Handled entirely by USB 2.0 hardware CRC16 + ACK/NAK/STALL. No application-layer checksum or sequence header.
- **Overflow / Out-of-State:** If `DAT_000573cc != 1`, packet length is `0`, or `(write_ptr + pkt_len - 0x070E1000) > 0x14000`, `D0FIFOCTR.BCLR` (`0x4000`) discards the packet.
- **Critical Firmware Quirk - DATA0/DATA1 Toggle Desync:** `SET_CONFIGURATION` (`0x09`), `CLEAR_FEATURE` (`0x01`), and `0xD1` do **not** clear `PIPE1`'s sequence toggle (`SQCLR`); only a **USB Bus Reset (`DVST`)** calls `usb0_reset_pipes()` (`USB0_PIPE1CTR |= 0x100`). If a host resets its EP2 OUT toggle to DATA0 (e.g., via `SET_CONFIGURATION`) after an odd-packet-count transfer, the RX64M hardware ACKs and silently discards the first 64 bytes (`0xFF 0xD8` SOI header), causing the JPEG decoder (`FUN_fff6511b`) to fail and render solid black. **Fix:** Either keep a single persistent USB Host session (never re-send `SET_CONFIGURATION` without a USB Bus Reset) or issue a USB Bus Reset before reconfiguring.

---

## 6. Host Transfer Sequence (ESP32-S3 Emulator)

```
ESP32-S3 (USB Host)                           FTM-300D Sub CPU (USB Device)
       │                                                    │
       ├── Assert +5V on VBUS (Pin 1) ─────────────────────►│ VBINT -> DPRPU=1 (D+ pull-up)
       ├── USB Reset + GET_DESCRIPTOR (0x06) ──────────────►│ Returns VID=0x26AA, PID=0x0000
       ├── SET_ADDRESS (0x05) + SET_CONFIGURATION (1) ─────►│ Queues EP1 IN [0x01, res, qual]
       │                                                    │
       ├── [Optional] Poll EP1 IN (0x81, 3B) ◄──────────────┤ [0x01, resolution, quality]
       ├── [Optional] CTRL IN  bReq=0xD4 (1B) ◄─────────────┤ quality byte
       │                                                    │
       │   (Phone sends validated 320x240 JPEG over BLE)    │
       │                                                    │
       ├── CTRL OUT bReq=0xD1 wVal=len[15:0] wIdx=len[23:16]►│ If ready & len<80KB: arm EP2 OUT
       ├── BULK OUT EP2 (0x02): raw JPEG in 64B chunks ────►│ Writes directly to 0x070E1000
       ├── CTRL OUT bReq=0xD2 wVal=0 wIdx=0 ───────────────►│ Complete: radio shows JPEG preview (Save/Send)
       │                                                    │
       │   (Trigger C4FM Data FR RF transmit)               │
       ├── CTRL OUT bReq=0xD3 wVal=1 wIdx=0 ───────────────►│ Image Transfer (TX) button pressed
       ├── [hold ~300 ms]                                   │
       └── CTRL OUT bReq=0xD3 wVal=0 wIdx=0 ───────────────►│ Released; radio keys up & TXs JPEG over C4FM
```

**Live hardware verification (2026-12-03, RPi 5 → FTM-300D):**
- `0xD4` → `[90]`, `EP1 IN` → `[1, 0, 90]`.
- `0xD1` → `EP2 OUT` (5,420 B baseline 320×240 JPEG) → `0xD2`: radio displayed JPEG preview with Save/Send prompt.
- `0xD3(1)` → 300 ms → `0xD3(0)`: radio keyed up and transmitted the JPEG over C4FM RF.

---

## 7. Backlog / Future Experiments

- **JPEG Polyglot / MPF (320×240 preview + embedded HD image):** Append a higher-resolution JPEG/WebP trailer after `0xFF 0xD9` (EOI) within the `< 81,920 B` (`0x14000`) SRAM cap. Standard radio decoders stop at `0xFF 0xD9` and render the 320×240 preview normally; test live whether FTM-300D TX/RX preserves all `g_usb_jpeg_expected_len` bytes past `0xFF 0xD9` onto the receiving radio's microSD card.
- **No Stock USB Readback:** Stock `USB0` firmware has no Bulk IN endpoint or SD read command (`EP0 0xD4` = 1 B quality, `EP1 IN` = 3 B status only). Pulling `I:\PHOTO\` over USB would require patching the RX64M Sub CPU firmware (see [hardware_interface.md](hardware_interface.md#4-future-research-internal-bluetooth-btm770p--sub-cpu-patching)).

