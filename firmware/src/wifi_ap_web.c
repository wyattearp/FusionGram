#include "wifi_ap_web.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "dns_server.h"
#include "mh85_protocol.h"
#include "ui_assets_gen.h"
#include "usb_host_yaesu.h"

static const char *TAG = "wifi_web";

#define AP_SSID_PREFIX "FusionGram"
#define AP_PASS        "fusiongram"
#define AP_CHAN        6

static char s_ap_ssid[33] = AP_SSID_PREFIX;

static uint8_t *s_jpeg_buf = NULL;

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
    return httpd_resp_sendstr(req, UI_INDEX_HTML);
}

static esp_err_t handle_css(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/css; charset=utf-8");
    return httpd_resp_sendstr(req, UI_STYLE_CSS);
}

static esp_err_t handle_js(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/javascript; charset=utf-8");
    return httpd_resp_sendstr(req, UI_APP_JS);
}

static esp_err_t handle_config(httpd_req_t *req) {
    return send_json(req, "200 OK", "{\"callsign\":\"N0CALL\"}");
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

static esp_err_t handle_captive_redirect(httpd_req_t *req, httpd_err_code_t err) {
    (void)err;
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://fusiongram.internal/");
    return httpd_resp_send(req, "Redirecting to FusionGram...", HTTPD_RESP_USE_STRLEN);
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
        uint8_t mac[6] = {0};
        esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
        snprintf(s_ap_ssid, sizeof(s_ap_ssid), "%s-%02x%02x%02x",
                 AP_SSID_PREFIX, mac[3], mac[4], mac[5]);

        wifi_config_t ap_cfg = {0};
        strncpy((char *)ap_cfg.ap.ssid, s_ap_ssid, sizeof(ap_cfg.ap.ssid) - 1);
        strncpy((char *)ap_cfg.ap.password, AP_PASS, sizeof(ap_cfg.ap.password) - 1);
        ap_cfg.ap.ssid_len = (uint8_t)strlen(s_ap_ssid);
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
        if (err == ESP_OK) {
            /* Units of 0.25 dBm: 40 = 10 dBm (reduces VBUS current spikes near the radio). */
            esp_wifi_set_max_tx_power(40);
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
        err = dns_server_start();
    }
    if (err == ESP_OK) {
        httpd_handle_t server = NULL;
        httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
        cfg.stack_size = 8192;
        cfg.max_uri_handlers = 12;
        err = httpd_start(&server, &cfg);
        if (err == ESP_OK) {
            const httpd_uri_t routes[] = {
                { .uri = "/",            .method = HTTP_GET,  .handler = handle_index },
                { .uri = "/style.css",   .method = HTTP_GET,  .handler = handle_css },
                { .uri = "/app.js",      .method = HTTP_GET,  .handler = handle_js },
                { .uri = "/api/config",  .method = HTTP_GET,  .handler = handle_config },
                { .uri = "/api/status",  .method = HTTP_GET,  .handler = handle_status },
                { .uri = "/api/bypass",  .method = HTTP_POST, .handler = handle_bypass },
                { .uri = "/api/preview", .method = HTTP_POST, .handler = handle_preview },
                { .uri = "/api/send",    .method = HTTP_POST, .handler = handle_send },
                { .uri = "/api/tx",      .method = HTTP_POST, .handler = handle_tx },
            };
            for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
                httpd_register_uri_handler(server, &routes[i]);
            }
            httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, handle_captive_redirect);
            ESP_LOGI(TAG, "SoftAP '%s' (pw '%s') captive portal -> http://fusiongram.internal/", s_ap_ssid, AP_PASS);
        }
    }
    return err;
}
