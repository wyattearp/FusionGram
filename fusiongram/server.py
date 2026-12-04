"""Lightweight mobile-first HTTP server & Web UI for FusionGram."""
from __future__ import annotations

import json
import urllib.parse
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from fusiongram.potato import potatoize
from fusiongram.protocol import FTM300DClient

MAX_UPLOAD_BYTES = 20 * 1024 * 1024  # 20 MB smartphone photo cap

HTML_PAGE = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>FusionGram — FTM-300D</title>
<style>
  :root { --bg:#0f172a; --card:#1e293b; --fg:#f8fafc; --muted:#94a3b8; --acc:#38bdf8; --ok:#22c55e; --warn:#f59e0b; --err:#ef4444; }
  * { box-sizing:border-box; font-family:system-ui,-apple-system,sans-serif; }
  body { margin:0; padding:14px; background:var(--bg); color:var(--fg); max-width:480px; margin-inline:auto; }
  h1 { font-size:1.3rem; margin:0 0 4px; display:flex; align-items:center; justify-content:space-between; }
  .pill { font-size:.75rem; padding:4px 10px; border-radius:999px; background:#334155; cursor:pointer; }
  .pill.ok { background:#14532d; color:#86efac; }
  .pill.warn { background:#78350f; color:#fde68a; }
  .pill.err { background:#7f1d1d; color:#fca5a5; }
  .warn-box { background:#451a03; border:1px solid #f59e0b; border-radius:10px; padding:10px; margin-top:10px; font-size:.82rem; display:none; }
  .warn-box pre { background:#0f172a; padding:8px; border-radius:6px; overflow-x:auto; color:#fde68a; margin:6px 0; font-size:.75rem; }
  .card { background:var(--card); border-radius:12px; padding:12px; margin-top:12px; }
  .preview-wrap { background:#020617; border-radius:8px; aspect-ratio:4/3; display:flex; align-items:center; justify-content:center; overflow:hidden; border:1px solid #334155; }
  .preview-wrap img { width:100%; height:100%; object-fit:contain; image-rendering:pixelated; }
  .meta { font-size:.82rem; color:var(--muted); margin-top:8px; display:flex; justify-content:space-between; }
  label { display:block; font-size:.82rem; color:var(--muted); margin-top:10px; }
  input[type="text"], select, input[type="range"] { width:100%; margin-top:4px; }
  input[type="text"], select { padding:10px; border-radius:8px; border:1px solid #475569; background:#0f172a; color:var(--fg); font-size:1rem; }
  .row { display:grid; grid-template-columns:1fr 1fr; gap:8px; }
  button, .file-btn { width:100%; padding:12px; border:none; border-radius:10px; font-size:.95rem; font-weight:600; cursor:pointer; text-align:center; display:block; }
  .file-btn { background:var(--acc); color:#082f49; }
  .btn-prev { background:#3b82f6; color:#fff; }
  .btn-tx { background:var(--err); color:#fff; }
  .btn-auto { background:var(--warn); color:#1c1917; margin-top:8px; }
  button:disabled { opacity:.45; cursor:not-allowed; }
  #log { font-size:.82rem; margin-top:10px; color:var(--muted); min-height:1.2em; word-break:break-word; }
</style>
</head>
<body>
  <h1>
    <span>FusionGram</span>
    <span id="status" class="pill" onclick="checkStatus()">Checking radio…</span>
  </h1>

  <div id="warnBox" class="warn-box">
    <strong>Unverified USB device detected</strong> — transfers blocked until bypassed.
    <pre id="warnDump"></pre>
    <div class="row">
      <button class="btn-prev" onclick="copyDump()">Copy Descriptor</button>
      <button class="btn-auto" style="margin-top:0" onclick="setBypass(true)">Bypass &amp; Try Anyway</button>
    </div>
  </div>

  <div class="card">
    <label class="file-btn">
      Choose or Take Photo
      <input id="file" type="file" accept="image/*" style="display:none">
    </label>
    <div class="preview-wrap" style="margin-top:10px">
      <img id="preview" alt="320x240 potato preview" style="display:none">
      <span id="placeholder" style="color:var(--muted);font-size:.9rem">320×240 QVGA Preview</span>
    </div>
    <div class="meta">
      <span id="metaSize">—</span>
      <span id="metaTx">—</span>
    </div>
  </div>

  <div class="card">
    <div class="row">
      <div>
        <label>Callsign Stamp</label>
        <input id="callsign" type="text" placeholder="DE KD8AQS" maxlength="24">
      </div>
      <div>
        <label>Crop / Fit</label>
        <select id="fit">
          <option value="cover">Crop 4:3</option>
          <option value="contain">Letterbox</option>
        </select>
      </div>
    </div>
    <label>Target Size: <strong id="kbVal">18</strong> KB <span style="color:var(--muted)">(max 79 KB)</span></label>
    <input id="targetKb" type="range" min="8" max="60" value="18">
  </div>

  <div class="card">
    <div class="row">
      <button id="btnPrev" class="btn-prev" disabled onclick="sendAction('preview')">Preview on Radio</button>
      <button id="btnTx" class="btn-tx" onclick="triggerTx()">Transmit RF</button>
    </div>
    <button id="btnAuto" class="btn-auto" disabled onclick="sendAction('send')">Preview + Auto-TX (3.5s)</button>
    <div id="log">Ready.</div>
  </div>

<script>
const $ = id => document.getElementById(id);
let rawFile = null;
let potatoBlobUrl = null;
let busy = false;

$("callsign").value = localStorage.getItem("fg_callsign") ?? "DE KD8AQS";
$("callsign").addEventListener("input", () => {
  localStorage.setItem("fg_callsign", $("callsign").value);
  schedulePotato();
});
$("fit").addEventListener("change", schedulePotato);
$("targetKb").addEventListener("input", () => {
  $("kbVal").textContent = $("targetKb").value;
  schedulePotato();
});
$("file").addEventListener("change", e => {
  rawFile = e.target.files[0] || null;
  schedulePotato();
});

let timer = null;
function schedulePotato() {
  clearTimeout(timer);
  if (rawFile) timer = setTimeout(updatePotato, 180);
}

function queryParams() {
  const p = new URLSearchParams({
    target_kb: $("targetKb").value,
    fit: $("fit").value,
    callsign: $("callsign").value.trim(),
  });
  return p.toString();
}

function setBusy(v, msg) {
  busy = v;
  $("btnPrev").disabled = v || !rawFile;
  $("btnAuto").disabled = v || !rawFile;
  $("btnTx").disabled = v;
  if (msg) $("log").textContent = msg;
}

async function checkStatus() {
  const el = $("status");
  const wb = $("warnBox");
  el.textContent = "Probing…";
  el.className = "pill";
  try {
    const r = await fetch("/api/status");
    const d = await r.json();
    if (d.state === "verified" && d.connected) {
      el.textContent = `FTM-300D OK • Q${d.quality ?? "?"}`;
      el.className = "pill ok";
      wb.style.display = "none";
    } else if (d.state === "unverified") {
      el.textContent = d.bypassed ? `Unverified (Bypassed) • Q${d.quality ?? "?"}` : "Unverified Device";
      el.className = "pill warn";
      $("warnDump").textContent = d.device ? d.device.summary : (d.error || "Unknown USB device");
      wb.style.display = d.bypassed ? "none" : "block";
    } else {
      el.textContent = "Radio Disconnected";
      el.className = "pill err";
      wb.style.display = "none";
    }
  } catch (e) {
    el.textContent = "Server Error";
    el.className = "pill err";
  }
}

async function setBypass(enabled) {
  await fetch("/api/bypass", { method: "POST", body: JSON.stringify({ bypass: enabled }) });
  await checkStatus();
}

function copyDump() {
  navigator.clipboard?.writeText($("warnDump").textContent || "");
  $("log").textContent = "Descriptor copied to clipboard.";
}

async function updatePotato() {
  if (!rawFile) return;
  $("log").textContent = "Potato-izing to 320×240…";
  try {
    const r = await fetch("/api/potato?" + queryParams(), { method: "POST", body: rawFile });
    if (!r.ok) throw new Error(await r.text());
    const bytes = parseInt(r.headers.get("X-Potato-Bytes") || "0", 10);
    const qual = r.headers.get("X-Potato-Quality") || "?";
    const blob = await r.blob();
    if (potatoBlobUrl) URL.revokeObjectURL(potatoBlobUrl);
    potatoBlobUrl = URL.createObjectURL(blob);
    $("preview").src = potatoBlobUrl;
    $("preview").style.display = "block";
    $("placeholder").style.display = "none";
    const kb = (bytes / 1024).toFixed(1);
    const estSec = Math.max(3, Math.round(bytes / 950));
    $("metaSize").textContent = `${kb} KB (Q${qual})`;
    $("metaTx").textContent = `~${estSec}s C4FM TX`;
    setBusy(false, "Potato ready.");
  } catch (e) {
    setBusy(false, "Error: " + e.message);
  }
}

async function sendAction(endpoint) {
  if (!rawFile || busy) return;
  const label = endpoint === "send" ? "Uploading + Auto-TX…" : "Uploading preview to FTM-300D…";
  setBusy(true, label);
  try {
    const r = await fetch(`/api/${endpoint}?` + queryParams(), { method: "POST", body: rawFile });
    const d = await r.json();
    if (!r.ok) throw new Error(d.error || r.statusText);
    setBusy(false, d.message || "Done.");
  } catch (e) {
    setBusy(false, "Failed: " + e.message);
  }
}

async function triggerTx() {
  if (busy) return;
  setBusy(true, "Pulsing 0xD3 TX trigger…");
  try {
    const r = await fetch("/api/tx", { method: "POST" });
    const d = await r.json();
    if (!r.ok) throw new Error(d.error || r.statusText);
    setBusy(false, d.message || "TX triggered.");
  } catch (e) {
    setBusy(false, "TX failed: " + e.message);
  }
}

checkStatus();
</script>
</body>
</html>
"""


def make_handler(client: FTM300DClient) -> type[BaseHTTPRequestHandler]:
    """Create an HTTP handler class bound to the given FTM300DClient."""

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
            if path == "/":
                self._send_bytes(HTTPStatus.OK, HTML_PAGE.encode("utf-8"), "text/html; charset=utf-8")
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
                    body = json.loads(self._read_body().decode("utf-8"))
                    client.set_bypass(bool(body.get("bypass", False)))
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
                    res = potatoize(self._read_body(), target_kb=target_kb, fit=fit, callsign=callsign)
                    sent = client.preview_jpeg(res.jpeg)
                    self._send_json(HTTPStatus.OK, {
                        "ok": True,
                        "bytes": sent,
                        "quality": res.quality,
                        "message": f"Previewed {sent} B (Q{res.quality}) on FTM-300D.",
                    })
                elif path == "/api/send":
                    res = potatoize(self._read_body(), target_kb=target_kb, fit=fit, callsign=callsign)
                    sent = client.send_and_tx(res.jpeg, settle_s=settle_s)
                    self._send_json(HTTPStatus.OK, {
                        "ok": True,
                        "bytes": sent,
                        "quality": res.quality,
                        "message": f"Sent {sent} B (Q{res.quality}) & triggered C4FM TX.",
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
