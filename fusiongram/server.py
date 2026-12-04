"""Lightweight mobile-first HTTP server serving shared ui/ assets for FusionGram."""
from __future__ import annotations

import json
import urllib.parse
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from fusiongram.potato import potatoize, validate_baseline_jpeg
from fusiongram.protocol import FTM300DClient

MAX_UPLOAD_BYTES = 20 * 1024 * 1024
ROOT_DIR = Path(__file__).resolve().parent.parent
UI_DIR = ROOT_DIR / "ui"
CALLSIGN_FILE = ROOT_DIR / "callsign.txt"


def _load_default_callsign() -> str:
    callsign = "N0CALL"
    if CALLSIGN_FILE.is_file():
        text = CALLSIGN_FILE.read_text(encoding="utf-8").strip()
        if text:
            callsign = text[:24]
    return callsign

STATIC_ROUTES: dict[str, tuple[str, str]] = {
    "/": ("index.html", "text/html; charset=utf-8"),
    "/style.css": ("style.css", "text/css; charset=utf-8"),
    "/app.js": ("app.js", "application/javascript; charset=utf-8"),
}


def _ensure_baseline_jpeg(raw: bytes, target_kb: int, fit: str, callsign: str) -> tuple[bytes, int | None]:
    """Use already-valid baseline JPEG from browser <canvas>, or potatoize raw image."""
    try:
        validate_baseline_jpeg(raw)
        return raw, None
    except ValueError:
        res = potatoize(raw, target_kb=target_kb, fit=fit, callsign=callsign)
        return res.jpeg, res.quality


def make_handler(client: FTM300DClient, ui_dir: Path = UI_DIR) -> type[BaseHTTPRequestHandler]:
    """Create an HTTP handler class bound to the given FTM300DClient and shared ui/ dir."""

    class FusionGramHandler(BaseHTTPRequestHandler):
        def _send_bytes(
            self,
            status: int,
            body: bytes,
            content_type: str,
            extra_headers: dict[str, str] | None = None,
        ) -> None:
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(body)))
            if extra_headers:
                for k, v in extra_headers.items():
                    self.send_header(k, v)
            self.end_headers()
            self.wfile.write(body)

        def _send_json(self, status: int, payload: dict) -> None:
            self._send_bytes(status, json.dumps(payload).encode("utf-8"), "application/json")

        def _read_body(self) -> bytes:
            length = int(self.headers.get("Content-Length", "0"))
            if length <= 0 or length > MAX_UPLOAD_BYTES:
                raise ValueError(f"Upload size {length} out of range (1..{MAX_UPLOAD_BYTES})")
            return self.rfile.read(length)

        def _parse_params(self) -> tuple[str, int, str, str, float]:
            parsed = urllib.parse.urlsplit(self.path)
            qs = urllib.parse.parse_qs(parsed.query)
            target_kb = int(qs.get("target_kb", ["18"])[0])
            fit = qs.get("fit", ["cover"])[0]
            callsign = qs.get("callsign", [""])[0]
            settle_s = float(qs.get("settle_s", ["3.5"])[0])
            return parsed.path, target_kb, fit, callsign, settle_s

        def do_GET(self) -> None:
            path = urllib.parse.urlsplit(self.path).path
            if path in STATIC_ROUTES:
                fname, ctype = STATIC_ROUTES[path]
                asset = ui_dir / fname
                if asset.is_file():
                    self._send_bytes(HTTPStatus.OK, asset.read_bytes(), ctype)
                else:
                    self._send_json(HTTPStatus.NOT_FOUND, {"error": f"Missing UI asset: {fname}"})
            elif path == "/api/config":
                self._send_json(HTTPStatus.OK, {"callsign": _load_default_callsign()})
            elif path == "/api/status":
                st = client.probe()
                self._send_json(HTTPStatus.OK, {
                    "connected": st.connected,
                    "state": st.state,
                    "bypassed": st.bypassed,
                    "quality": st.quality,
                    "resolution": st.resolution,
                    "device": st.device.to_dict() if st.device else None,
                    "error": st.error,
                })
            else:
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found"})

        def do_POST(self) -> None:
            try:
                path, target_kb, fit, callsign, settle_s = self._parse_params()
                if path == "/api/bypass":
                    raw = self.rfile.read(int(self.headers.get("Content-Length", "0")))
                    body = json.loads(raw.decode("utf-8")) if raw else {"bypass": True}
                    client.set_bypass(bool(body.get("bypass", True)))
                    self._send_json(HTTPStatus.OK, {"ok": True})
                elif path == "/api/tx":
                    client.trigger_tx()
                    self._send_json(HTTPStatus.OK, {"ok": True, "message": "TX triggered (0xD3)."})
                elif path == "/api/potato":
                    res = potatoize(self._read_body(), target_kb=target_kb, fit=fit, callsign=callsign)
                    self._send_bytes(
                        HTTPStatus.OK,
                        res.jpeg,
                        "image/jpeg",
                        {"X-Potato-Bytes": str(len(res.jpeg)), "X-Potato-Quality": str(res.quality)},
                    )
                elif path == "/api/preview":
                    jpg, qual = _ensure_baseline_jpeg(self._read_body(), target_kb, fit, callsign)
                    sent = client.preview_jpeg(jpg)
                    self._send_json(HTTPStatus.OK, {
                        "ok": True,
                        "bytes": sent,
                        "quality": qual,
                        "message": f"Previewed {sent} B on FTM-300D.",
                    })
                elif path == "/api/send":
                    jpg, qual = _ensure_baseline_jpeg(self._read_body(), target_kb, fit, callsign)
                    sent = client.send_and_tx(jpg, settle_s=settle_s)
                    self._send_json(HTTPStatus.OK, {
                        "ok": True,
                        "bytes": sent,
                        "quality": qual,
                        "message": f"Sent {sent} B & triggered C4FM TX.",
                    })
                else:
                    self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found"})
            except PermissionError as exc:
                self._send_json(HTTPStatus.FORBIDDEN, {"error": str(exc)})
            except ValueError as exc:
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": str(exc)})
            except Exception as exc:
                self._send_json(HTTPStatus.INTERNAL_SERVER_ERROR, {"error": str(exc)})

    return FusionGramHandler


def run_server(host: str = "0.0.0.0", port: int = 8080, client: FTM300DClient | None = None) -> None:
    srv = ThreadingHTTPServer((host, port), make_handler(client or FTM300DClient()))
    print(f"FusionGram listening on http://{host}:{port}")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        srv.server_close()
