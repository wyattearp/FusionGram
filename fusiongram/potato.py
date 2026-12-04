"""320x240 baseline JPEG 'potato-izer' for Yaesu FTM-300D C4FM Snapshot."""
from __future__ import annotations

import io
from dataclasses import dataclass
from PIL import Image, ImageDraw, ImageFont, ImageOps

TARGET_W = 320
TARGET_H = 240
MAX_JPEG_BYTES = 0x14000 - 1  # 81,919 bytes hard cap in FTM-300D Sub CPU


@dataclass(frozen=True)
class PotatoResult:
    jpeg: bytes
    quality: int
    width: int = TARGET_W
    height: int = TARGET_H


def validate_baseline_jpeg(data: bytes) -> None:
    """Raise ValueError if data is not a valid baseline JPEG within FTM-300D limits."""
    err = None
    if len(data) < 4 or len(data) > MAX_JPEG_BYTES:
        err = f"JPEG size {len(data)} out of range (4..{MAX_JPEG_BYTES})"
    elif not (data.startswith(b"\xff\xd8") and data.endswith(b"\xff\xd9")):
        err = "Missing JPEG SOI (FFD8) or EOI (FFD9)"
    elif b"\xff\xc0" not in data:
        err = "Not a baseline JPEG (missing SOF0 FFC0)"
    if err is not None:
        raise ValueError(err)


def _fit_qvga(img: Image.Image, mode: str) -> Image.Image:
    rgb = ImageOps.exif_transpose(img).convert("RGB")
    if mode == "contain":
        contained = ImageOps.contain(rgb, (TARGET_W, TARGET_H), method=Image.Resampling.LANCZOS)
        canvas = Image.new("RGB", (TARGET_W, TARGET_H), (0, 0, 0))
        ox = (TARGET_W - contained.width) // 2
        oy = (TARGET_H - contained.height) // 2
        canvas.paste(contained, (ox, oy))
        result = canvas
    else:
        result = ImageOps.fit(rgb, (TARGET_W, TARGET_H), method=Image.Resampling.LANCZOS)
    return result


def _stamp_callsign(img: Image.Image, callsign: str) -> Image.Image:
    text = callsign.strip().upper()[:24]
    if not text:
        return img

    out = img.copy()
    draw = ImageDraw.Draw(out, "RGBA")
    try:
        font = ImageFont.load_default(size=16)
    except TypeError:
        font = ImageFont.load_default()

    bbox = draw.textbbox((0, 0), text, font=font)
    tw = bbox[2] - bbox[0]
    th = bbox[3] - bbox[1]
    pad_x, pad_y = 6, 4
    x0 = TARGET_W - tw - pad_x * 2 - 4
    y0 = TARGET_H - th - pad_y * 2 - 4
    draw.rectangle([x0, y0, TARGET_W - 4, TARGET_H - 4], fill=(0, 0, 0, 170))
    draw.text((x0 + pad_x, y0 + pad_y - bbox[1]), text, fill=(255, 230, 0, 255), font=font)
    return out


def _encode_jpeg(img: Image.Image, quality: int) -> bytes:
    buf = io.BytesIO()
    img.save(
        buf,
        format="JPEG",
        quality=quality,
        subsampling="4:2:0",
        progressive=False,
        optimize=False,
    )
    return buf.getvalue()


def potatoize(
    raw_bytes: bytes,
    target_kb: int = 18,
    fit: str = "cover",
    callsign: str = "",
) -> PotatoResult:
    """Convert any Pillow-readable image into a 320x240 baseline JPEG under target_kb."""
    if not raw_bytes:
        raise ValueError("Empty image input")

    target_bytes = max(4096, min(int(target_kb) * 1024, MAX_JPEG_BYTES))
    with Image.open(io.BytesIO(raw_bytes)) as src:
        qvga = _fit_qvga(src, fit)

    if callsign.strip():
        qvga = _stamp_callsign(qvga, callsign)

    # Binary search quality in [10..90] to get highest quality <= target_bytes
    lo, hi = 10, 90
    best_q = lo
    best_jpg = _encode_jpeg(qvga, lo)

    while lo <= hi:
        mid = (lo + hi) // 2
        cand = _encode_jpeg(qvga, mid)
        if len(cand) <= target_bytes:
            best_q = mid
            best_jpg = cand
            lo = mid + 1
        else:
            hi = mid - 1

    validate_baseline_jpeg(best_jpg)
    return PotatoResult(jpeg=best_jpg, quality=best_q)
