#include "wifi_ap_web.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "mh85_protocol.h"
#include "usb_host_yaesu.h"

static const char *TAG = "wifi_web";

#define AP_SSID "FusionGram"
#define AP_PASS "fusiongram"
#define AP_CHAN 6

static uint8_t *s_jpeg_buf = NULL;

/* Mobile Web UI with client-side HTML5 <canvas> 320x240 baseline JPEG potatoizer */
static const char HTML_INDEX[] =
"<!doctype html><html lang='en'><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1,maximum-scale=1'>"
"<title>FusionGram ESP32-S3</title><style>"
":root{--bg:#0f172a;--card:#1e293b;--fg:#f8fafc;--muted:#94a3b8;--acc:#38bdf8;--err:#ef4444;--warn:#f59e0b}"
"*{box-sizing:border-box;font-family:system-ui,sans-serif}"
"body{margin:0;padding:14px;background:var(--bg);color:var(--fg);max-width:480px;margin-inline:auto}"
"h1{font-size:1.25rem;margin:0 0 6px;display:flex;justify-content:space-between;align-items:center}"
".pill{font-size:.75rem;padding:4px 10px;border-radius:999px;background:#334155;cursor:pointer}"
".pill.ok{background:#14532d;color:#86efac}.pill.warn{background:#78350f;color:#fde68a}.pill.err{background:#7f1d1d;color:#fca5a5}"
".wb{background:#451a03;border:1px solid #f59e0b;border-radius:10px;padding:10px;margin-top:10px;font-size:.8rem;display:none}"
".wb pre{background:#0f172a;padding:6px;border-radius:6px;color:#fde68a;overflow-x:auto;margin:6px 0}"
".card{background:var(--card);border-radius:12px;padding:12px;margin-top:12px}"
"canvas{width:100%;aspect-ratio:4/3;background:#020617;border-radius:8px;border:1px solid #334155;image-rendering:pixelated}"
".meta{font-size:.82rem;color:var(--muted);margin-top:6px;display:flex;justify-content:space-between}"
"label{display:block;font-size:.82rem;color:var(--muted);margin-top:8px}"
"input[type=text],select,input[type=range]{width:100%;margin-top:4px}"
"input[type=text],select{padding:10px;border-radius:8px;border:1px solid #475569;background:#0f172a;color:var(--fg)}"
".row{display:grid;grid-template-columns:1fr 1fr;gap:8px}"
"button,.file-btn{width:100%;padding:12px;border:none;border-radius:10px;font-size:.95rem;font-weight:600;cursor:pointer;text-align:center;display:block}"
".file-btn{background:var(--acc);color:#082f49}.btn-prev{background:#3b82f6;color:#fff}"
".btn-tx{background:var(--err);color:#fff}.btn-auto{background:var(--warn);color:#1c1917;margin-top:8px}"
"button:disabled{opacity:.45}#log{font-size:.82rem;margin-top:10px;color:var(--muted);min-height:1.2em}"
"</style></head><body>"
"<h1><span>FusionGram S3</span><span id='st' class='pill' onclick='probe()'>Checking…</span></h1>"
"<div id='wb' class='wb'><b>Unverified USB device</b> — transfers blocked.<pre id='wd'></pre>"
"<div class='row'><button class='btn-prev' onclick='cp()'>Copy</button>"
"<button class='btn-auto' style='margin-top:0' onclick='bypass()'>Bypass</button></div></div>"
"<div class='card'><label class='file-btn'>Choose / Take Photo"
"<input id='f' type='file' accept='image/*' style='display:none'></label>"
"<canvas id='c' width='320' height='240' style='margin-top:10px'></canvas>"
"<div class='meta'><span id='ms'>—</span><span id='mt'>—</span></div></div>"
"<div class='card'><div class='row'>"
"<div><label>Callsign</label><input id='cs' type='text' maxlength='24'></div>"
"<div><label>Fit</label><select id='fit'><option value='cover'>Crop 4:3</option><option value='contain'>Letterbox</option></select></div>"
"</div><label>Target: <b id='kv'>18</b> KB</label>"
"<input id='kb' type='range' min='8' max='60' value='18'></div>"
"<div class='card'><div class='row'>"
"<button id='bp' class='btn-prev' disabled onclick=\"postImg('preview')\">Preview on Radio</button>"
"<button id='bt' class='btn-tx' onclick='tx()'>Transmit RF</button></div>"
"<button id='ba' class='btn-auto' disabled onclick=\"postImg('send')\">Preview + Auto-TX (3.5s)</button>"
"<div id='log'>Ready.</div></div>"
"<script>"
"const $=id=>document.getElementById(id),ctx=$('c').getContext('2d');"
"let img=null,blob=null,busy=false;"
"$('cs').value=localStorage.getItem('fg_cs')||'DE KD8AQS';"
"$('cs').oninput=()=>{localStorage.setItem('fg_cs',$('cs').value);render()};"
"$('fit').onchange=render;$('kb').oninput=()=>{$('kv').textContent=$('kb').value;render()};"
"$('f').onchange=e=>{const file=e.target.files[0];if(!file)return;const u=URL.createObjectURL(file);"
"const i=new Image();i.onload=()=>{URL.revokeObjectURL(u);img=i;render()};i.src=u};"
"function setBusy(v,m){busy=v;$('bp').disabled=v||!blob;$('ba').disabled=v||!blob;$('bt').disabled=v;if(m)$('log').textContent=m}"
"async function toJpg(q){return new Promise(r=>$('c').toBlob(r,'image/jpeg',q))}"
"async function render(){if(!img)return;ctx.fillStyle='#000';ctx.fillRect(0,0,320,240);"
"const fit=$('fit').value,ir=img.width/img.height,tr=320/240;let w,h,x,y;"
"if((fit==='cover')?(ir>tr):(ir<tr)){h=240;w=h*ir;x=(320-w)/2;y=0}else{w=320;h=w/ir;x=0;y=(240-h)/2}"
"ctx.drawImage(img,x,y,w,h);"
"const t=$('cs').value.trim().toUpperCase();"
"if(t){ctx.font='bold 16px sans-serif';const tw=ctx.measureText(t).width;"
"ctx.fillStyle='rgba(0,0,0,.68)';ctx.fillRect(316-tw-12,212,tw+12,24);"
"ctx.fillStyle='#ffe600';ctx.fillText(t,316-tw-6,230)}"
"const lim=parseInt($('kb').value,10)*1024;let lo=.1,hi=.9,best=await toJpg(.1),bq=10;"
"for(let k=0;k<7;k++){const m=(lo+hi)/2,b=await toJpg(m);if(b&&b.size<=lim){best=b;bq=Math.round(m*100);lo=m}else hi=m}"
"blob=best;$('ms').textContent=(blob.size/1024).toFixed(1)+' KB (Q'+bq+')';"
"$('mt').textContent='~'+Math.max(3,Math.round(blob.size/950))+'s C4FM';setBusy(false,'Potato ready.')}"
"async function probe(){const e=$('st'),w=$('wb');e.textContent='Probing…';e.className='pill';"
"try{const d=await(await fetch('/api/status')).json();"
"if(d.state==='verified'&&d.connected){e.textContent='FTM-300D OK • Q'+d.quality;e.className='pill ok';w.style.display='none'}"
"else if(d.state==='unverified'){e.textContent=d.bypassed?'Bypassed • Q'+d.quality:'Unverified Device';e.className='pill warn';"
"$('wd').textContent=d.summary||'Unknown USB';w.style.display=d.bypassed?'none':'block'}"
"else{e.textContent='Radio Disconnected';e.className='pill err';w.style.display='none'}}"
"catch(_){e.textContent='Error';e.className='pill err'}}"
"async function bypass(){await fetch('/api/bypass',{method:'POST'});probe()}"
"function cp(){navigator.clipboard&&navigator.clipboard.writeText($('wd').textContent);$('log').textContent='Copied.'}"
"async function postImg(ep){if(!blob||busy)return;setBusy(true,ep==='send'?'Sending + TX…':'Uploading preview…');"
"try{const r=await fetch('/api/'+ep,{method:'POST',body:blob});const d=await r.json();"
"if(!r.ok)throw new Error(d.error||r.statusText);setBusy(false,d.message||'Done.')}"
"catch(e){setBusy(false,'Failed: '+e.message)}}"
"async function tx(){if(busy)return;setBusy(true,'Pulsing 0xD3 TX…');"
"try{const r=await fetch('/api/tx',{method:'POST'});const d=await r.json();"
"if(!r.ok)throw new Error(d.error||r.statusText);setBusy(false,d.message||'TX triggered.')}"
"catch(e){setBusy(false,'TX failed: '+e.message)}}"
"probe();</script></body></html>";

static esp_err_t send_json(httpd_req_t *req, const char *status_str, const char *json) {
    httpd_resp_set_status(req, status_str);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, json);
}

static esp_err_t read_jpeg_body(httpd_req_t *req, size_t *len_out) {
    esp_err_t err = ESP_OK;
    size_t total = req->content_len;
    size_t got = 0;

    if (total < 4 || total > MH85_MAX_JPEG_BYTES || s_jpeg_buf == NULL) {
        err = ESP_ERR_INVALID_SIZE;
    }
    while (err == ESP_OK && got < total) {
        int r = httpd_req_recv(req, (char *)(s_jpeg_buf + got), total - got);
        if (r <= 0) {
            err = ESP_FAIL;
        } else {
            got += (size_t)r;
        }
    }
    if (err == ESP_OK) {
        *len_out = got;
    }
    return err;
}

static esp_err_t handle_index(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, HTML_INDEX, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_status(httpd_req_t *req) {
    yaesu_dev_info_t dev = {0};
    mh85_status_t st = {0};
    char buf[256];

    usb_yaesu_get_dev_info(&dev);
    const char *state = !dev.connected ? "disconnected" : (dev.verified ? "verified" : "unverified");
    if (dev.connected && (dev.verified || dev.bypassed)) {
        usb_yaesu_probe(&st);
    }
    snprintf(buf, sizeof(buf),
             "{\"connected\":%s,\"state\":\"%s\",\"bypassed\":%s,\"quality\":%u,\"resolution\":%u,"
             "\"summary\":\"VID=0x%04X PID=0x%04X bcd=0x%04X class=%02X/%02X/%02X\"}",
             dev.connected ? "true" : "false",
             state,
             dev.bypassed ? "true" : "false",
             (unsigned)st.quality, (unsigned)st.resolution,
             (unsigned)dev.vid, (unsigned)dev.pid, (unsigned)dev.bcd_device,
             (unsigned)dev.dev_class, (unsigned)dev.dev_subclass, (unsigned)dev.dev_protocol);
    return send_json(req, "200 OK", buf);
}

static esp_err_t handle_bypass(httpd_req_t *req) {
    usb_yaesu_set_bypass(true);
    return send_json(req, "200 OK", "{\"ok\":true}");
}

static esp_err_t handle_upload(httpd_req_t *req, bool auto_tx) {
    size_t len = 0;
    esp_err_t http_rc = read_jpeg_body(req, &len);
    esp_err_t resp_rc = ESP_OK;

    if (http_rc != ESP_OK) {
        resp_rc = send_json(req, "400 Bad Request", "{\"error\":\"JPEG body missing or > 79 KB\"}");
    } else {
        mh85_err_t rc = auto_tx
            ? usb_yaesu_send_and_tx(s_jpeg_buf, len, 3500, 300)
            : usb_yaesu_preview(s_jpeg_buf, len);
        if (rc == MH85_OK) {
            char msg[128];
            snprintf(msg, sizeof(msg),
                     "{\"ok\":true,\"bytes\":%u,\"message\":\"%s (%u B)\"}",
                     (unsigned)len,
                     auto_tx ? "Sent & triggered C4FM TX" : "Previewed on FTM-300D",
                     (unsigned)len);
            resp_rc = send_json(req, "200 OK", msg);
        } else {
            resp_rc = send_json(req, "500 Internal Server Error", "{\"error\":\"USB transfer failed or radio not ready\"}");
        }
    }
    return resp_rc;
}

static esp_err_t handle_preview(httpd_req_t *req) {
    return handle_upload(req, false);
}

static esp_err_t handle_send(httpd_req_t *req) {
    return handle_upload(req, true);
}

static esp_err_t handle_tx(httpd_req_t *req) {
    mh85_err_t rc = usb_yaesu_tx(300);
    return (rc == MH85_OK)
        ? send_json(req, "200 OK", "{\"ok\":true,\"message\":\"TX triggered (0xD3).\"}")
        : send_json(req, "500 Internal Server Error", "{\"error\":\"Radio not connected\"}");
}

static esp_err_t start_softap(void) {
    esp_err_t err = esp_netif_init();
    if (err == ESP_OK) {
        err = esp_event_loop_create_default();
    }
    if (err == ESP_OK) {
        esp_netif_create_default_wifi_ap();
        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        err = esp_wifi_init(&cfg);
    }
    if (err == ESP_OK) {
        wifi_config_t ap_cfg = {0};
        strncpy((char *)ap_cfg.ap.ssid, AP_SSID, sizeof(ap_cfg.ap.ssid) - 1);
        strncpy((char *)ap_cfg.ap.password, AP_PASS, sizeof(ap_cfg.ap.password) - 1);
        ap_cfg.ap.ssid_len = (uint8_t)strlen(AP_SSID);
        ap_cfg.ap.channel = AP_CHAN;
        ap_cfg.ap.max_connection = 4;
        ap_cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;

        err = esp_wifi_set_mode(WIFI_MODE_AP);
        if (err == ESP_OK) {
            err = esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
        }
        if (err == ESP_OK) {
            err = esp_wifi_start();
        }
    }
    return err;
}

esp_err_t wifi_ap_web_start(void) {
    esp_err_t err = ESP_OK;

    s_jpeg_buf = (uint8_t *)malloc(MH85_MAX_JPEG_BYTES + 1U);
    if (s_jpeg_buf == NULL) {
        err = ESP_ERR_NO_MEM;
    }
    if (err == ESP_OK) {
        err = start_softap();
    }
    if (err == ESP_OK) {
        httpd_handle_t server = NULL;
        httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
        cfg.stack_size = 8192;
        err = httpd_start(&server, &cfg);
        if (err == ESP_OK) {
            const httpd_uri_t routes[] = {
                { .uri = "/",            .method = HTTP_GET,  .handler = handle_index },
                { .uri = "/api/status",  .method = HTTP_GET,  .handler = handle_status },
                { .uri = "/api/bypass",  .method = HTTP_POST, .handler = handle_bypass },
                { .uri = "/api/preview", .method = HTTP_POST, .handler = handle_preview },
                { .uri = "/api/send",    .method = HTTP_POST, .handler = handle_send },
                { .uri = "/api/tx",      .method = HTTP_POST, .handler = handle_tx },
            };
            for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
                httpd_register_uri_handler(server, &routes[i]);
            }
            ESP_LOGI(TAG, "SoftAP '%s' (pw '%s') -> http://192.168.4.1", AP_SSID, AP_PASS);
        }
    }
    return err;
}
