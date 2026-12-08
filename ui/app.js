"use strict";

const $ = (id) => document.getElementById(id);
const canvas = $("canvas");
const ctx = canvas.getContext("2d");

let loadedImg = null;
let potatoBlob = null;
let busy = false;
let radioReady = false;
let camStream = null;

// Interactive crop/pan/zoom/rotate state
let zoom = 1.0;
let panX = 0;
let panY = 0;
let rotDeg = 0;
let dragging = false;
let dragStartX = 0;
let dragStartY = 0;

const savedStamp = localStorage.getItem("fg_stamp_on") === "1";
$("stampOn").checked = savedStamp;
$("callsign").disabled = !savedStamp;
$("callsign").value = localStorage.getItem("fg_callsign") || "N0CALL";

async function loadConfig() {
  if (localStorage.getItem("fg_callsign")) return;
  try {
    const res = await fetch("/api/config");
    if (res.ok) {
      const cfg = await res.json();
      if (cfg.callsign) $("callsign").value = cfg.callsign;
    }
  } catch (_) {}
}

function setBusy(state, msg) {
  busy = state;
  $("btnPrev").disabled = state || !potatoBlob || !radioReady;
  $("btnAuto").disabled = state || !potatoBlob || !radioReady;
  $("btnTx").disabled = state || !radioReady;
  if (msg) $("log").textContent = msg;
}

function resetTransform() {
  zoom = 1.0;
  panX = 0;
  panY = 0;
  rotDeg = 0;
  $("zoom").value = "1";
  $("zoomVal").textContent = "1.0×";
}

function canvasToJpeg(quality) {
  return new Promise((resolve) => canvas.toBlob(resolve, "image/jpeg", quality));
}

async function renderPotato() {
  if (!loadedImg) return;

  ctx.save();
  ctx.fillStyle = "#000";
  ctx.fillRect(0, 0, 320, 240);

  const rotated = rotDeg % 180 !== 0;
  const srcW = rotated ? loadedImg.height : loadedImg.width;
  const srcH = rotated ? loadedImg.width : loadedImg.height;
  const fit = $("fit").value;
  const ir = srcW / srcH;
  const tr = 320 / 240;

  let drawW, drawH;
  if (fit === "cover" ? ir > tr : ir < tr) {
    drawH = 240 * zoom;
    drawW = drawH * ir;
  } else {
    drawW = 320 * zoom;
    drawH = drawW / ir;
  }

  ctx.translate(160 + panX, 120 + panY);
  ctx.rotate((rotDeg * Math.PI) / 180);
  if (rotated) {
    ctx.drawImage(loadedImg, -drawH / 2, -drawW / 2, drawH, drawW);
  } else {
    ctx.drawImage(loadedImg, -drawW / 2, -drawH / 2, drawW, drawH);
  }
  ctx.restore();

  const stamp = $("stampOn").checked ? $("callsign").value.trim().toUpperCase().slice(0, 24) : "";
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
  $("editBar").hidden = false;

  const kb = (potatoBlob.size / 1024).toFixed(1);
  const estSec = Math.max(3, Math.round(potatoBlob.size / 950));
  $("metaSize").textContent = `${kb} KB (Q${bestQ})`;
  $("metaTx").textContent = `~${estSec}s C4FM TX`;
  setBusy(false, "Drag to pan, zoom/rotate, then Preview or TX.");
}

function loadImageFile(file) {
  if (!file) return;
  const url = URL.createObjectURL(file);
  const img = new Image();
  img.onload = () => {
    URL.revokeObjectURL(url);
    loadedImg = img;
    resetTransform();
    renderPotato();
  };
  img.src = url;
}

function stopLiveCamera() {
  if (camStream) {
    camStream.getTracks().forEach((t) => t.stop());
    camStream = null;
  }
  $("camVideo").srcObject = null;
  $("liveCamWrap").hidden = true;
}

async function openLiveCameraIfSupported(e) {
  // On plain HTTP (e.g. http://192.168.4.1 on ESP32 AP), getUserMedia is unavailable,
  // so let the native <input capture="environment"> open the phone camera directly.
  if (!navigator.mediaDevices || !navigator.mediaDevices.getUserMedia) {
    return;
  }
  e.preventDefault();
  try {
    camStream = await navigator.mediaDevices.getUserMedia({
      video: { facingMode: { ideal: "environment" } },
      audio: false,
    });
    $("camVideo").srcObject = camStream;
    $("liveCamWrap").hidden = false;
    $("log").textContent = "Camera live — tap Snap Photo.";
  } catch (err) {
    // Fallback to native file camera input if permission/device fails
    $("fileCam").click();
  }
}

function snapFromLiveCamera() {
  const video = $("camVideo");
  if (!video.videoWidth || !video.videoHeight) return;
  const tmp = document.createElement("canvas");
  tmp.width = video.videoWidth;
  tmp.height = video.videoHeight;
  tmp.getContext("2d").drawImage(video, 0, 0);
  const img = new Image();
  img.onload = () => {
    loadedImg = img;
    resetTransform();
    renderPotato();
  };
  img.src = tmp.toDataURL("image/jpeg", 0.95);
  stopLiveCamera();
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
      radioReady = true;
      pill.textContent = `FTM-300D OK • Q${data.quality ?? "?"}`;
      pill.className = "pill ok";
      warnBox.hidden = true;
    } else if (data.state === "unverified") {
      radioReady = Boolean(data.bypassed);
      pill.textContent = data.bypassed ? `Bypassed • Q${data.quality ?? "?"}` : "Unverified Device";
      pill.className = "pill warn";
      $("warnDump").textContent = dumpText;
      warnBox.hidden = Boolean(data.bypassed);
    } else {
      radioReady = false;
      pill.textContent = "Radio Disconnected";
      pill.className = "pill err";
      warnBox.hidden = true;
    }
  } catch (err) {
    radioReady = false;
    pill.textContent = "Server Error";
    pill.className = "pill err";
  }
  setBusy(busy);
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

// Drag-to-pan on the 320x240 preview canvas (mouse + touch via Pointer Events)
canvas.addEventListener("pointerdown", (e) => {
  if (!loadedImg) return;
  dragging = true;
  dragStartX = e.clientX;
  dragStartY = e.clientY;
  canvas.setPointerCapture(e.pointerId);
});
canvas.addEventListener("pointermove", (e) => {
  if (!dragging) return;
  const scale = 320 / canvas.getBoundingClientRect().width;
  panX += (e.clientX - dragStartX) * scale;
  panY += (e.clientY - dragStartY) * scale;
  dragStartX = e.clientX;
  dragStartY = e.clientY;
  renderPotato();
});
canvas.addEventListener("pointerup", () => { dragging = false; });
canvas.addEventListener("pointercancel", () => { dragging = false; });

$("status").addEventListener("click", checkStatus);
$("btnPrev").addEventListener("click", () => sendAction("preview"));
$("btnAuto").addEventListener("click", () => sendAction("send"));
$("btnTx").addEventListener("click", triggerTx);
$("btnBypass").addEventListener("click", enableBypass);
$("btnCopy").addEventListener("click", () => {
  if (navigator.clipboard) navigator.clipboard.writeText($("warnDump").textContent || "");
  $("log").textContent = "Descriptor copied to clipboard.";
});
$("camLabel").addEventListener("click", openLiveCameraIfSupported);
$("btnSnap").addEventListener("click", snapFromLiveCamera);
$("btnCamCancel").addEventListener("click", stopLiveCamera);
$("filePick").addEventListener("change", (e) => loadImageFile(e.target.files[0]));
$("fileCam").addEventListener("change", (e) => loadImageFile(e.target.files[0]));
$("zoom").addEventListener("input", () => {
  zoom = parseFloat($("zoom").value);
  $("zoomVal").textContent = zoom.toFixed(1) + "×";
  renderPotato();
});
$("btnRotate").addEventListener("click", () => {
  rotDeg = (rotDeg + 90) % 360;
  renderPotato();
});
$("btnResetView").addEventListener("click", () => {
  resetTransform();
  renderPotato();
});
$("stampOn").addEventListener("change", () => {
  const on = $("stampOn").checked;
  localStorage.setItem("fg_stamp_on", on ? "1" : "0");
  $("callsign").disabled = !on;
  renderPotato();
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

loadConfig();
checkStatus();
