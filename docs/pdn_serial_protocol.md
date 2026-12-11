# Yaesu FTM-300D Rear 10-Pin `DATA` (PDN Serial) Protocol Specification

Derived from `FTM-300D_MAIN_ver14.bin` (Renesas H8SX firmware) and cross-checked with Yaesu's `CT-167` / `SCU-20` / `SCU-39` / `SCU-58` 10-pin Mini-DIN `DATA` interface.

---

## 1. Physical Interface & Compatible Radios

Unlike the head-unit `J2180` jack (which is USB 2.0 Full-Speed to the `SUB` RX64M CPU), the **rear-body 10-pin Mini-DIN `DATA` jack** connects directly to the **`MAIN` H8SX CPU** UART + analog packet/PTT lines. It is separate from the `MIC` jack (does **not** replace the microphone).

- **Connector:** Proprietary Yaesu non-standard 10-pin Mini-DIN (`CT-167` bare wire, `SCU-20`/`SCU-39`/`SCU-56`/`SCU-58` USB serial, `CT-163` TNC+DB9; *not* `CT-164`, which omits `TXD`/`RXD`/`RTS`/`CTS`).
- **Pinout:** See [hardware_interface.md](hardware_interface.md#5-rear-body-10-pin-mini-din-data-jack--stock-pdn-serial-protocol) (`Pin 7 = TXD`, `Pin 8 = RXD`, `Pin 9 = CTS`, `Pin 10 = RTS`, `Pin 2 = GND`, plus analog `PKD`/`RX 9600`/`RX 1200`/`PSK`).
- **Shared Yaesu Mobile Family:** The same rear 10-pin Mini-DIN `DATA` + WIRES-X PDN interface is used across `FTM-100D`, `FTM-200D`, `FTM-300D`, `FTM-310D`, `FTM-400D/XD`, `FTM-500D`, and `FTM-510D` (plus `DR-1XE`/`DR-2XE` repeaters).

---

## 2. Wire Framing (`FUN_00063a90` / `FUN_000640ac`)

Incoming bytes on the rear `DATA` UART are buffered and framed by `FUN_00063a90` and dispatched by `FUN_000640ac`:

```text
0x01  <cmd>  <len4_ascii_hex>  <payload ...>  0x04  <csum2>
```

| Field | Size | Encoding / Notes |
|---|---:|---|
| `SOH` | 1 B | `0x01` frame start |
| `cmd` | 1 B | ASCII command byte (`'B'`, `'C'`, `'D'`, `'E'`, `'F'`, `'G'`, `'M'`, `'N'`, `'P'`, `'R'`, `'S'`, `'V'`) |
| `len4` | 4 B | ASCII hex length |
| `payload` | N B | Command-specific ASCII / ASCII-hex payload |
| `EOT` | 1 B | `0x04` end-of-payload marker |
| `csum2` | 2 B | Frame checksum trailer |

---

## 3. Command Reference (`FTM-300D_MAIN_ver14.bin`)

### Host → Radio (`FUN_000640ac` Dispatcher)

| Cmd | Handler | Purpose & Side Effects |
|---|---|---|
| `'D'` | `FUN_000642bc` | **PC / PDN Data Mode:** Toggles PC/data mode (`DAT_ffffaea7 \|= 1`). |
| `'F'` | `FUN_000649ce` | **Stage C4FM Frame for TX:** Parses 8 control bytes (`0x00ff20d6..0x00ff20dd`, `'F'`/`0x46` = keep unchanged), copies 60-byte C4FM header (`0x00ff20de`, `0x3c` bytes) to `0xffff9bce`, decodes ASCII-hex payload pairs (`0x00ff211a..` until `0x04`) via `FUN_00066030` into SRAM `0x00ff1450`, sets `_DAT_ffff973a` length, and sets `DAT_ffffaea7 \|= 2`. |
| `'S'` | `FUN_00064bba` | **Key / Unkey PTT:** Drives PTT state (`DAT_ffffaea0 \|= 1`). When staged (`DAT_ffffaea7 & 2`), `FUN_000634ea` copies `0x00ff1450 -> 0x00ff0000` (10/20-byte C4FM superframes) for RF TX. |
| `'M'` | `FUN_00064fe2` | **Mode / Status:** Queries or sets operating mode/status. |
| `'P'` | `FUN_00064c5e` | **Unit / Radio ID:** Reads radio/PDN identification info. |
| `'B'` | `FUN_00064256` | Auxiliary control / baud / buffer command. |
| `'C'`, `'E'`, `'N'`, `'V'` | `FUN_000640ac` | Control, error/echo, node, and version/update subcommands. |

### Radio → Host (RX Stream)

| Cmd | Emitter | Purpose |
|---|---|---|
| `'G'` | `FUN_00065aa4` | **RX C4FM Header:** Streams received C4FM frame header metadata to host. |
| `'R'` | `FUN_00065d22` | **RX C4FM Packet:** Streams received C4FM text/data payload to host. |

---

## 4. Transport Split vs. `J2180` USB (Dual-Cable Architecture)

Call-graph tracing in `MAIN` (`FUN_0002c26c` / `FUN_0002ecbc` → `FUN_0002baf2()`) confirms:
- **Raw JPEG Picture Snap (`0xD1` + `0xD2` + `0xD3`) is `J2180` USB-only** (`SUB` → `MAIN` SRAM).
- **Direct C4FM text/data TX/RX (`'D'`/`'F'`/`'S'` & `'G'`/`'R'`) is rear 10-pin `DATA` UART** (`MAIN`).

Combining both on one ESP32-S3 dongle gives full stock-firmware JPEG photo TX and C4FM text/data TX/RX with zero radio firmware modifications.
