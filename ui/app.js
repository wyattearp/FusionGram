"use strict";

const $ = (id) => document.getElementById(id);
const canvas = $("canvas");
const ctx = canvas.getContext("2d");

let loadedImg = null;
let potatoBlob = null;
let busy = false;

$("callsign").value = localStorage.getItem("fg_callsign") || "DE KD8AQS";

function setBusy(state, msg) {
  busy = state;
  $("btnPrev").disabled = state || !potatoBlob;
  $("btnAuto").disabled = state || !potatoBlob;
  $("btnTx").disabled = state;
  if (msg) $("log").textContent = msg;
}

function canvasToJpeg(quality) {
  return new Promise((resolve) => canvas.toBlob(resolve, "image/jpeg", quality));
}

async function renderPotato() {
  if (!loadedImg) return;

  ctx.fillStyle = "#000";
  ctx.fillRect(0, 0, 320, 240);

  const fit = $("fit").value;
  const ir = loadedImg.width / loadedImg.height;
  const tr = 320 / 240;
  let w, h, x, y;
  if (fit === "cover" ? ir > tr : ir < tr) {
    h = 240;
    w = h * ir;
    x = (320 - w) / 2;
    y = 0;
  } else {
    w = 320;
    h = w / ir;
    x = 0;
    y = (240 - h) / 2;
  }
  ctx.drawImage(loadedImg, x, y, w, h);

  const stamp = $("callsign").value.trim().toUpperCase().slice(0, 24);
  if (stamp) {
    ctx.font = "bold 16px system-ui, sans-serif";
    const tw = ctx.measureText(stamp).width;
    ctx.fillStyle = "rgba(0, 0, 0, 0.68)";
    ctx.fillRect(316 - tw - 12, 212, tw + 12, 24);
    ctx.fillStyle = "#ffe600";
    ctx.fillText(stamp, 316 - tw - 6, 230);
  }

  const maxBytes = parseInt($("targetKb").value, 10) * 1024;
  let lo = 0.1;
  let hi = 0.9;
  let best = await canvasToJpeg(0.1);
  let bestQ = 10;

  for (let i = 0; i < 7; i++) {
    const mid = (lo + hi) / 2;
    const cand = await canvasToJpeg(mid);
    if (cand && cand.size <= maxBytes) {
      best = cand;
      bestQ = Math.round(mid * 100);
      lo = mid;
    } else {
      hi = mid;
    }
  }

  potatoBlob = best;
  canvas.style.display = "block";
  $("placeholder").style.display = "none";

  const kb = (potatoBlob.size / 1024).toFixed(1);
  const estSec = Math.max(3, Math.round(potatoBlob.size / 950));
  $("metaSize").textContent = `${kb} KB (Q${bestQ})`;
  $("metaTx").textContent = `~${estSec}s C4FM TX`;
  setBusy(false, "320×240 baseline JPEG ready.");
}

async function checkStatus() {
  const pill = $("status");
  const warnBox = $("warnBox");
  pill.textContent = "Probing…";
  pill.className = "pill";

  try {
    const res = await fetch("/api/status");
    const data = await res.json();
    const dumpText = (data.device && data.device.summary) || data.summary || data.error || "Unknown USB device";

    if (data.state === "verified" && data.connected) {
      pill.textContent = `FTM-300D OK • Q${data.quality ?? "?"}`;
      pill.className = "pill ok";
      warnBox.hidden = true;
    } else if (data.state === "unverified") {
      pill.textContent = data.bypassed ? `Bypassed • Q${data.quality ?? "?"}` : "Unverified Device";
      pill.className = "pill warn";
      $("warnDump").textContent = dumpText;
      warnBox.hidden = Boolean(data.bypassed);
    } else {
      pill.textContent = "Radio Disconnected";
      pill.className = "pill err";
      warnBox.hidden = true;
    }
  } catch (err) {
    pill.textContent = "Server Error";
    pill.className = "pill err";
  }
}

async function sendAction(endpoint) {
  if (!potatoBlob || busy) return;
  const msg = endpoint === "send" ? "Uploading + Auto-TX (3.5s)…" : "Uploading preview to radio…";
  setBusy(true, msg);

  try {
    const res = await fetch(`/api/${endpoint}`, { method: "POST", body: potatoBlob });
    const data = await res.json();
    if (!res.ok) throw new Error(data.error || res.statusText);
    setBusy(false, data.message || "Done.");
  } catch (err) {
    setBusy(false, "Failed: " + err.message);
  }
}

async function triggerTx() {
  if (busy) return;
  setBusy(true, "Pulsing 0xD3 TX trigger…");

  try {
    const res = await fetch("/api/tx", { method: "POST" });
    const data = await res.json();
    if (!res.ok) throw new Error(data.error || res.statusText);
    setBusy(false, data.message || "TX triggered.");
  } catch (err) {
    setBusy(false, "TX failed: " + err.message);
  }
}

async function enableBypass() {
  await fetch("/api/bypass", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ bypass: true }),
  });
  await checkStatus();
}

$("status").addEventListener("click", checkStatus);
$("btnPrev").addEventListener("click", () => sendAction("preview"));
$("btnAuto").addEventListener("click", () => sendAction("send"));
$("btnTx").addEventListener("click", triggerTx);
$("btnBypass").addEventListener("click", enableBypass);
$("btnCopy").addEventListener("click", () => {
  if (navigator.clipboard) navigator.clipboard.writeText($("warnDump").textContent || "");
  $("log").textContent = "Descriptor copied to clipboard.";
});
$("callsign").addEventListener("input", () => {
  localStorage.setItem("fg_callsign", $("callsign").value);
  renderPotato();
});
$("fit").addEventListener("change", renderPotato);
$("targetKb").addEventListener("input", () => {
  $("kbVal").textContent = $("targetKb").value;
  renderPotato();
});
$("file").addEventListener("change", (e) => {
  const file = e.target.files[0];
  if (!file) return;
  const url = URL.createObjectURL(file);
  const img = new Image();
  img.onload = () => {
    URL.revokeObjectURL(url);
    loadedImg = img;
    renderPotato();
  };
  img.src = url;
});

checkStatus();
