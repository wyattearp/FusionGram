"""Unit tests for FusionGram potatoizer, USB Host protocol, and HTTP server."""
from __future__ import annotations

import io
import json
import threading
import unittest
import urllib.error
import urllib.request
from http.server import ThreadingHTTPServer

from PIL import Image

from fusiongram.potato import MAX_JPEG_BYTES, TARGET_H, TARGET_W, potatoize, validate_baseline_jpeg
from fusiongram.protocol import (
    BULK_CHUNK_SIZE,
    DeviceDescriptorInfo,
    FTM300DClient,
    FTM300D_PID,
    REQ_END_JPEG,
    REQ_GET_QUALITY,
    REQ_START_JPEG,
    REQ_TX_TRIGGER,
    VERIFIED_CLASS,
    VERIFIED_SUBCLASS,
    YAESU_VID,
)
from fusiongram.server import make_handler


class MockTransport:
    """In-memory USB Host mock for happy/sad FTM-300D protocol tests."""

    def __init__(
        self,
        fail_open: bool = False,
        quality: int = 90,
        resolution: int = 0,
        vid: int = YAESU_VID,
        pid: int = FTM300D_PID,
        dev_class: int = VERIFIED_CLASS,
        dev_subclass: int = VERIFIED_SUBCLASS,
    ) -> None:
        self.fail_open = fail_open
        self.quality = quality
        self.resolution = resolution
        self.vid = vid
        self.pid = pid
        self.dev_class = dev_class
        self.dev_subclass = dev_subclass
        self.opened = 0
        self.closed = 0
        self.ctrl_outs: list[tuple[int, int, int]] = []
        self.bulk_chunks: list[bytes] = []

    def inspect_device(self) -> DeviceDescriptorInfo | None:
        if self.fail_open:
            return None
        return DeviceDescriptorInfo(
            vid=self.vid,
            pid=self.pid,
            bcd_device=0x0100,
            dev_class=self.dev_class,
            dev_subclass=self.dev_subclass,
            dev_protocol=0x00,
            endpoints=("0x02(attr=2,max=64)", "0x81(attr=3,max=64)"),
        )

    def open_and_reset(self) -> None:
        if self.fail_open:
            raise RuntimeError("FTM-300D not connected")
        self.opened += 1

    def close(self) -> None:
        self.closed += 1

    def ctrl_in(self, b_request: int, w_value: int, w_index: int, length: int) -> bytes:
        assert b_request == REQ_GET_QUALITY
        return bytes([self.quality])[:length]

    def ctrl_out(self, b_request: int, w_value: int, w_index: int) -> None:
        self.ctrl_outs.append((b_request, w_value, w_index))

    def int_in(self, length: int, timeout_ms: int) -> bytes:
        return bytes([0x01, self.resolution, self.quality])

    def bulk_out(self, data: bytes, timeout_ms: int) -> int:
        assert len(data) <= BULK_CHUNK_SIZE
        self.bulk_chunks.append(data)
        return len(data)


def _make_sample_png(w: int = 800, h: int = 600) -> bytes:
    img = Image.new("RGB", (w, h), (40, 120, 200))
    buf = io.BytesIO()
    img.save(buf, format="PNG")
    return buf.getvalue()


class TestFusionGram(unittest.TestCase):
    def test_potatoize_happy_cover_and_callsign(self) -> None:
        res = potatoize(_make_sample_png(1200, 900), target_kb=15, fit="cover", callsign="de n0call")
        validate_baseline_jpeg(res.jpeg)
        self.assertLessEqual(len(res.jpeg), 15 * 1024)
        with Image.open(io.BytesIO(res.jpeg)) as out:
            self.assertEqual(out.size, (TARGET_W, TARGET_H))

    def test_potatoize_happy_contain_portrait(self) -> None:
        res = potatoize(_make_sample_png(600, 1200), target_kb=12, fit="contain")
        validate_baseline_jpeg(res.jpeg)
        with Image.open(io.BytesIO(res.jpeg)) as out:
            self.assertEqual(out.size, (TARGET_W, TARGET_H))

    def test_potatoize_sad_empty_and_garbage(self) -> None:
        with self.assertRaises(ValueError):
            potatoize(b"")
        with self.assertRaises(Exception):
            potatoize(b"not an image at all")

    def test_validate_baseline_jpeg_sad_cases(self) -> None:
        with self.assertRaises(ValueError):
            validate_baseline_jpeg(b"\xff\xd8\xff\xd9")  # missing SOF0
        with self.assertRaises(ValueError):
            validate_baseline_jpeg(b"\x00\x00\xff\xc0\xff\xd9")  # missing SOI
        with self.assertRaises(ValueError):
            validate_baseline_jpeg(b"\xff\xd8\xff\xc0" + b"\x00" * MAX_JPEG_BYTES + b"\xff\xd9")

    def test_protocol_probe_happy_and_sad(self) -> None:
        good = FTM300DClient(MockTransport(quality=50, resolution=1))
        st = good.probe()
        self.assertTrue(st.connected)
        self.assertEqual(st.quality, 50)
        self.assertEqual(st.resolution, 1)

        bad = FTM300DClient(MockTransport(fail_open=True))
        st_bad = bad.probe()
        self.assertFalse(st_bad.connected)
        self.assertIsNotNone(st_bad.error)

    def test_protocol_preview_and_send_sequence(self) -> None:
        jpeg = potatoize(_make_sample_png(), target_kb=12).jpeg
        mock = MockTransport()
        client = FTM300DClient(mock)

        sent = client.send_and_tx(jpeg, settle_s=0.0, hold_s=0.0)
        self.assertEqual(sent, len(jpeg))
        self.assertEqual(b"".join(mock.bulk_chunks), jpeg)
        self.assertEqual((mock.opened, mock.closed), (1, 1))
        self.assertEqual(mock.ctrl_outs, [
            (REQ_START_JPEG, len(jpeg) & 0xFFFF, (len(jpeg) >> 16) & 0xFF),
            (REQ_END_JPEG, 0, 0),
            (REQ_TX_TRIGGER, 1, 0),
            (REQ_TX_TRIGGER, 0, 0),
        ])

    def test_protocol_rejects_invalid_jpeg(self) -> None:
        mock = MockTransport()
        client = FTM300DClient(mock)
        with self.assertRaises(ValueError):
            client.preview_jpeg(b"bad")
        self.assertEqual(mock.opened, 0)

    def test_protocol_unverified_device_blocked_until_bypassed(self) -> None:
        jpeg = potatoize(_make_sample_png(), target_kb=12).jpeg
        mock = MockTransport(vid=YAESU_VID, pid=0x0001)  # e.g. hypothetical other Yaesu radio
        client = FTM300DClient(mock)

        st = client.probe()
        self.assertEqual(st.state, "unverified")
        self.assertFalse(st.bypassed)
        self.assertIn("PID=0x0001", st.device.summary())

        with self.assertRaises(PermissionError):
            client.preview_jpeg(jpeg)
        self.assertEqual(mock.opened, 0)

        client.set_bypass(True)
        st2 = client.probe()
        self.assertEqual(st2.state, "unverified")
        self.assertTrue(st2.bypassed)
        self.assertEqual(client.preview_jpeg(jpeg), len(jpeg))

        # Disconnect clears bypass automatically
        mock.fail_open = True
        self.assertEqual(client.probe().state, "disconnected")
        mock.fail_open = False
        with self.assertRaises(PermissionError):
            client.preview_jpeg(jpeg)

    def test_http_endpoints_happy_and_sad(self) -> None:
        mock = MockTransport(quality=90, resolution=0)
        client = FTM300DClient(mock)
        srv = ThreadingHTTPServer(("127.0.0.1", 0), make_handler(client))
        port = srv.server_address[1]
        t = threading.Thread(target=srv.serve_forever, daemon=True)
        t.start()
        try:
            base = f"http://127.0.0.1:{port}"
            with urllib.request.urlopen(f"{base}/api/status") as r:
                st = json.loads(r.read())
                self.assertTrue(st["connected"])
                self.assertEqual(st["quality"], 90)

            png = _make_sample_png()
            req = urllib.request.Request(f"{base}/api/potato?target_kb=14&callsign=DE+N0CALL", data=png, method="POST")
            with urllib.request.urlopen(req) as r:
                jpg = r.read()
                validate_baseline_jpeg(jpg)
                self.assertEqual(int(r.headers["X-Potato-Bytes"]), len(jpg))

            req = urllib.request.Request(f"{base}/api/preview?target_kb=14", data=png, method="POST")
            with urllib.request.urlopen(req) as r:
                body = json.loads(r.read())
                self.assertTrue(body["ok"])
                self.assertGreater(body["bytes"], 0)

            bad_req = urllib.request.Request(f"{base}/api/potato", data=b"", method="POST")
            with self.assertRaises(urllib.error.HTTPError) as ctx:
                urllib.request.urlopen(bad_req)
            self.assertEqual(ctx.exception.code, 400)
        finally:
            srv.shutdown()
            srv.server_close()


if __name__ == "__main__":
    unittest.main()
