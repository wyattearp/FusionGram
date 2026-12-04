#!/usr/bin/env python3
"""Live USB Host test script for FTM-300D (VID=0x26AA, PID=0x0000).

Requires: pip install pyusb (and pillow if using --gen)
Run with sudo or appropriate udev permissions.
"""
import argparse
import io
import sys
import time
import usb.core
import usb.util

VID = 0x26AA
PID = 0x0000
EP_BULK_OUT = 0x02
EP_INT_IN = 0x81
MAX_JPEG_LEN = 0x14000  # 81,920 bytes hard cap in FTM-300D Sub CPU


def _default_callsign() -> str:
    from pathlib import Path
    f = Path(__file__).resolve().parent.parent / "callsign.txt"
    return f.read_text(encoding="utf-8").strip()[:24] if f.is_file() else "DE N0CALL"


def make_test_jpeg() -> bytes:
    from PIL import Image, ImageDraw, ImageFont
    img = Image.new("RGB", (320, 240), (15, 35, 110))
    draw = ImageDraw.Draw(img)
    draw.rectangle([10, 10, 310, 230], outline=(255, 220, 0), width=6)
    draw.rectangle([24, 24, 296, 80], fill=(200, 40, 40))
    try:
        font_lg = ImageFont.load_default(size=32)
        font_md = ImageFont.load_default(size=24)
    except TypeError:
        font_lg = ImageFont.load_default()
        font_md = font_lg
    draw.text((48, 34), "FUSIONGRAM", fill=(255, 255, 255), font=font_lg)
    draw.text((70, 110), _default_callsign(), fill=(255, 230, 0), font=font_lg)
    draw.text((78, 165), "320x240 C4FM", fill=(180, 240, 255), font=font_md)
    buf = io.BytesIO()
    img.save(buf, format="JPEG", quality=75, progressive=False, optimize=False)
    return buf.getvalue()


def validate_jpeg(data: bytes) -> None:
    if len(data) < 4 or len(data) >= MAX_JPEG_LEN:
        raise ValueError(f"JPEG size {len(data)} out of range (4..{MAX_JPEG_LEN - 1})")
    if not (data.startswith(b"\xff\xd8") and data.endswith(b"\xff\xd9")):
        raise ValueError("Missing SOI (FFD8) or EOI (FFD9)")
    if b"\xff\xc0" not in data:
        raise ValueError("Not a baseline JPEG (missing SOF0 FFC0)")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("jpeg", nargs="?", help="Path to 320x240 baseline JPEG")
    ap.add_argument("--gen", action="store_true", help="Generate a 320x240 test JPEG")
    ap.add_argument("--probe-only", action="store_true", help="Only read 0xD4 and EP1 IN")
    ap.add_argument("--d3-only", action="store_true", help="Only pulse 0xD3(1) then 0xD3(0)")
    ap.add_argument("--no-d3", action="store_true", help="Skip 0xD3 TX trigger after transfer")
    ap.add_argument("--tx-delay", type=float, default=3.5, help="Delay after 0xD2 before 0xD3 TX pulse (s)")
    ap.add_argument("--d3-hold", type=float, default=0.3, help="0xD3(1) hold duration (s)")
    args = ap.parse_args()

    dev = usb.core.find(idVendor=VID, idProduct=PID)
    if dev is None:
        print(f"FTM-300D ({VID:#06x}:{PID:#06x}) not found.", file=sys.stderr)
        return 1

    # USB Bus Reset triggers DVST -> usb0_reset_pipes() (SQCLR) on the FTM-300D,
    # preventing DATA0/DATA1 toggle desync (which silently drops the first 64B JPEG header!).
    dev.reset()
    dev.set_configuration()
    usb.util.claim_interface(dev, 0)

    try:
        # 1. Read quality via 0xD4
        q = dev.ctrl_transfer(0xC0, 0xD4, 0, 0, 1, timeout=1000)
        print(f"0xD4 quality: {list(q)} ({q[0]})")

        # 2. Poll EP1 IN (3-byte report: [0x01, resolution, quality])
        try:
            rpt = dev.read(EP_INT_IN, 64, timeout=1000)
            print(f"EP1 IN (0x81): {list(rpt)} (id={rpt[0]}, res={rpt[1]}, qual={rpt[2]})")
        except usb.core.USBError as e:
            print(f"EP1 IN read error: {e}")

        if args.probe_only:
            return 0

        if args.d3_only:
            dev.ctrl_transfer(0x40, 0xD3, 1, 0, None, timeout=1000)
            print("0xD3(1) sent")
            time.sleep(args.d3_hold)
            dev.ctrl_transfer(0x40, 0xD3, 0, 0, None, timeout=1000)
            print("0xD3(0) sent")
            return 0

        if args.gen:
            jpeg = make_test_jpeg()
        elif args.jpeg:
            jpeg = open(args.jpeg, "rb").read()
        else:
            print("Pass a JPEG file, --gen, or --probe-only.", file=sys.stderr)
            return 2

        validate_jpeg(jpeg)
        n = len(jpeg)
        print(f"Sending JPEG: {n} bytes (wValue={n & 0xFFFF:#06x}, wIndex={(n >> 16) & 0xFF:#04x})")

        # 3. 0xD1 start transfer
        dev.ctrl_transfer(0x40, 0xD1, n & 0xFFFF, (n >> 16) & 0xFF, None, timeout=1000)
        print("0xD1 ACKed (radio ready, EP2 OUT armed)")

        # 4. Stream raw JPEG over EP2 OUT in 64-byte chunks
        sent = 0
        for off in range(0, n, 64):
            chunk = jpeg[off:off + 64]
            sent += dev.write(EP_BULK_OUT, chunk, timeout=2000)
        print(f"EP2 OUT streamed {sent}/{n} bytes")

        # 5. 0xD2 transfer complete
        dev.ctrl_transfer(0x40, 0xD2, 0, 0, None, timeout=1000)
        print("0xD2 ACKed (transfer complete)")

        # 6. Wait for radio to save/preview, then pulse 0xD3(1)->0xD3(0) to trigger C4FM TX
        if not args.no_d3:
            print(f"Waiting {args.tx_delay}s for radio preview/save...")
            time.sleep(args.tx_delay)
            dev.ctrl_transfer(0x40, 0xD3, 1, 0, None, timeout=1000)
            print("0xD3(1) sent (TX trigger)")
            time.sleep(args.d3_hold)
            dev.ctrl_transfer(0x40, 0xD3, 0, 0, None, timeout=1000)
            print("0xD3(0) sent")

    finally:
        usb.util.release_interface(dev, 0)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
