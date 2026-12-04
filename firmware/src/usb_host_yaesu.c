#include "usb_host_yaesu.h"

#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "usb/usb_host.h"

static const char *TAG = "usb_yaesu";

typedef struct {
    usb_host_client_handle_t client_hdl;
    usb_device_handle_t dev_hdl;
    SemaphoreHandle_t io_lock;
    SemaphoreHandle_t xfer_done;
    usb_transfer_t *xfer;
    yaesu_dev_info_t dev_info;
    volatile int last_status;
    volatile int last_actual;
} yaesu_usb_ctx_t;

static yaesu_usb_ctx_t s_ctx;

static bool is_transfer_allowed(const yaesu_usb_ctx_t *c) {
    return c->dev_info.connected && (c->dev_info.verified || c->dev_info.bypassed);
}

static void xfer_cb(usb_transfer_t *transfer) {
    yaesu_usb_ctx_t *c = (yaesu_usb_ctx_t *)transfer->context;
    c->last_status = (transfer->status == USB_TRANSFER_STATUS_COMPLETED) ? 0 : -1;
    c->last_actual = (int)transfer->actual_num_bytes;
    xSemaphoreGive(c->xfer_done);
}

static void client_event_cb(const usb_host_client_event_msg_t *event_msg, void *arg) {
    yaesu_usb_ctx_t *c = (yaesu_usb_ctx_t *)arg;

    if (event_msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
        usb_device_handle_t dev = NULL;
        if (usb_host_device_open(c->client_hdl, event_msg->new_dev.address, &dev) == ESP_OK) {
            const usb_device_desc_t *desc = NULL;
            if (usb_host_get_device_descriptor(dev, &desc) == ESP_OK &&
                usb_host_interface_claim(c->client_hdl, dev, 0, 0) == ESP_OK) {
                bool verified = (desc->idVendor == MH85_YAESU_VID &&
                                 desc->idProduct == MH85_FTM300D_PID &&
                                 desc->bDeviceClass == 0xFF &&
                                 desc->bDeviceSubClass == 0x01);
                c->dev_hdl = dev;
                c->dev_info.connected = true;
                c->dev_info.verified = verified;
                c->dev_info.bypassed = false;
                c->dev_info.vid = desc->idVendor;
                c->dev_info.pid = desc->idProduct;
                c->dev_info.bcd_device = desc->bcdDevice;
                c->dev_info.dev_class = desc->bDeviceClass;
                c->dev_info.dev_subclass = desc->bDeviceSubClass;
                c->dev_info.dev_protocol = desc->bDeviceProtocol;
                ESP_LOGI(TAG, "USB attached VID=%04X PID=%04X class=%02X/%02X/%02X (%s)",
                         desc->idVendor, desc->idProduct, desc->bDeviceClass,
                         desc->bDeviceSubClass, desc->bDeviceProtocol,
                         verified ? "verified FTM-300D" : "UNVERIFIED");
            } else {
                usb_host_device_close(c->client_hdl, dev);
            }
        }
    } else if (event_msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
        if (event_msg->dev_gone.dev_hdl == c->dev_hdl) {
            memset(&c->dev_info, 0, sizeof(c->dev_info));
            usb_host_interface_release(c->client_hdl, c->dev_hdl, 0);
            usb_host_device_close(c->client_hdl, c->dev_hdl);
            c->dev_hdl = NULL;
            ESP_LOGW(TAG, "USB device disconnected (bypass cleared)");
        }
    }
}

static void usb_lib_task(void *arg) {
    (void)arg;
    while (true) {
        uint32_t flags = 0;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
            usb_host_device_free_all();
        }
    }
}

static void usb_client_task(void *arg) {
    yaesu_usb_ctx_t *c = (yaesu_usb_ctx_t *)arg;
    while (true) {
        usb_host_client_handle_events(c->client_hdl, portMAX_DELAY);
    }
}

static int ops_ctrl_in(void *ctx, uint8_t b_req, uint16_t w_val, uint16_t w_idx, uint8_t *buf, uint16_t len) {
    yaesu_usb_ctx_t *c = (yaesu_usb_ctx_t *)ctx;
    int rc = -1;

    if (is_transfer_allowed(c) && c->dev_hdl != NULL && len <= 64) {
        usb_setup_packet_t *setup = (usb_setup_packet_t *)c->xfer->data_buffer;
        setup->bmRequestType = 0xC0;
        setup->bRequest = b_req;
        setup->wValue = w_val;
        setup->wIndex = w_idx;
        setup->wLength = len;

        c->xfer->device_handle = c->dev_hdl;
        c->xfer->bEndpointAddress = 0x00;
        c->xfer->num_bytes = sizeof(usb_setup_packet_t) + len;
        c->xfer->timeout_ms = 1000;
        c->xfer->callback = xfer_cb;
        c->xfer->context = c;

        if (usb_host_transfer_submit_control(c->client_hdl, c->xfer) == ESP_OK &&
            xSemaphoreTake(c->xfer_done, pdMS_TO_TICKS(1500)) == pdTRUE &&
            c->last_status == 0 && c->last_actual >= (int)sizeof(usb_setup_packet_t)) {
            int got = c->last_actual - (int)sizeof(usb_setup_packet_t);
            if (got > (int)len) {
                got = (int)len;
            }
            memcpy(buf, c->xfer->data_buffer + sizeof(usb_setup_packet_t), (size_t)got);
            rc = got;
        }
    }
    return rc;
}

static int ops_ctrl_out(void *ctx, uint8_t b_req, uint16_t w_val, uint16_t w_idx) {
    yaesu_usb_ctx_t *c = (yaesu_usb_ctx_t *)ctx;
    int rc = -1;

    if (is_transfer_allowed(c) && c->dev_hdl != NULL) {
        usb_setup_packet_t *setup = (usb_setup_packet_t *)c->xfer->data_buffer;
        setup->bmRequestType = 0x40;
        setup->bRequest = b_req;
        setup->wValue = w_val;
        setup->wIndex = w_idx;
        setup->wLength = 0;

        c->xfer->device_handle = c->dev_hdl;
        c->xfer->bEndpointAddress = 0x00;
        c->xfer->num_bytes = sizeof(usb_setup_packet_t);
        c->xfer->timeout_ms = 1000;
        c->xfer->callback = xfer_cb;
        c->xfer->context = c;

        if (usb_host_transfer_submit_control(c->client_hdl, c->xfer) == ESP_OK &&
            xSemaphoreTake(c->xfer_done, pdMS_TO_TICKS(1500)) == pdTRUE &&
            c->last_status == 0) {
            rc = 0;
        }
    }
    return rc;
}

static int ops_int_in(void *ctx, uint8_t *buf, uint16_t len, uint32_t timeout_ms) {
    yaesu_usb_ctx_t *c = (yaesu_usb_ctx_t *)ctx;
    int rc = -1;

    if (is_transfer_allowed(c) && c->dev_hdl != NULL && len <= 64) {
        c->xfer->device_handle = c->dev_hdl;
        c->xfer->bEndpointAddress = MH85_EP_INT_IN;
        c->xfer->num_bytes = 64;
        c->xfer->timeout_ms = timeout_ms;
        c->xfer->callback = xfer_cb;
        c->xfer->context = c;

        if (usb_host_transfer_submit(c->xfer) == ESP_OK &&
            xSemaphoreTake(c->xfer_done, pdMS_TO_TICKS(timeout_ms + 500)) == pdTRUE &&
            c->last_status == 0) {
            int got = c->last_actual < (int)len ? c->last_actual : (int)len;
            memcpy(buf, c->xfer->data_buffer, (size_t)got);
            rc = got;
        }
    }
    return rc;
}

static int ops_bulk_out(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms) {
    yaesu_usb_ctx_t *c = (yaesu_usb_ctx_t *)ctx;
    int rc = -1;

    if (is_transfer_allowed(c) && c->dev_hdl != NULL && len <= MH85_BULK_CHUNK_SIZE) {
        memcpy(c->xfer->data_buffer, data, len);
        c->xfer->device_handle = c->dev_hdl;
        c->xfer->bEndpointAddress = MH85_EP_BULK_OUT;
        c->xfer->num_bytes = len;
        c->xfer->timeout_ms = timeout_ms;
        c->xfer->callback = xfer_cb;
        c->xfer->context = c;

        if (usb_host_transfer_submit(c->xfer) == ESP_OK &&
            xSemaphoreTake(c->xfer_done, pdMS_TO_TICKS(timeout_ms + 500)) == pdTRUE &&
            c->last_status == 0) {
            rc = c->last_actual;
        }
    }
    return rc;
}

static void ops_delay_ms(void *ctx, uint32_t ms) {
    (void)ctx;
    vTaskDelay(pdMS_TO_TICKS(ms));
}

static mh85_usb_ops_t make_ops(void) {
    mh85_usb_ops_t ops = {
        .ctx = &s_ctx,
        .bus_reset = NULL, /* Single persistent USB Host session keeps DATA0/DATA1 in sync */
        .ctrl_in = ops_ctrl_in,
        .ctrl_out = ops_ctrl_out,
        .int_in = ops_int_in,
        .bulk_out = ops_bulk_out,
        .delay_ms = ops_delay_ms,
    };
    return ops;
}

esp_err_t usb_yaesu_init(void) {
    esp_err_t err = ESP_OK;

    memset(&s_ctx, 0, sizeof(s_ctx));
    s_ctx.io_lock = xSemaphoreCreateMutex();
    s_ctx.xfer_done = xSemaphoreCreateBinary();

    const usb_host_config_t host_cfg = {
        .skip_phy_setup = false,
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
    };
    err = usb_host_install(&host_cfg);
    if (err == ESP_OK) {
        const usb_host_client_config_t client_cfg = {
            .is_synchronous = false,
            .max_num_event_msg = 8,
            .async = {
                .client_event_callback = client_event_cb,
                .callback_arg = &s_ctx,
            },
        };
        err = usb_host_client_register(&client_cfg, &s_ctx.client_hdl);
    }
    if (err == ESP_OK) {
        err = usb_host_transfer_alloc(128, 0, &s_ctx.xfer);
    }
    if (err == ESP_OK) {
        xTaskCreatePinnedToCore(usb_lib_task, "usb_lib", 4096, NULL, 5, NULL, 1);
        xTaskCreatePinnedToCore(usb_client_task, "usb_cli", 4096, &s_ctx, 5, NULL, 1);
        ESP_LOGI(TAG, "USB Host initialized on Core 1 (waiting for 26AA:0000)");
    }
    return err;
}

bool usb_yaesu_is_connected(void) {
    return s_ctx.dev_info.connected;
}

void usb_yaesu_get_dev_info(yaesu_dev_info_t *out) {
    if (out != NULL) {
        *out = s_ctx.dev_info;
    }
}

void usb_yaesu_set_bypass(bool enabled) {
    if (xSemaphoreTake(s_ctx.io_lock, pdMS_TO_TICKS(1000)) == pdTRUE) {
        s_ctx.dev_info.bypassed = enabled && s_ctx.dev_info.connected;
        xSemaphoreGive(s_ctx.io_lock);
    }
}

mh85_err_t usb_yaesu_probe(mh85_status_t *out) {
    mh85_err_t err = MH85_ERR_NOT_CONNECTED;
    mh85_usb_ops_t ops = make_ops();

    if (xSemaphoreTake(s_ctx.io_lock, pdMS_TO_TICKS(3000)) == pdTRUE) {
        if (is_transfer_allowed(&s_ctx)) {
            err = mh85_probe(&ops, out);
        } else if (out != NULL) {
            memset(out, 0, sizeof(*out));
        }
        xSemaphoreGive(s_ctx.io_lock);
    }
    return err;
}

mh85_err_t usb_yaesu_preview(const uint8_t *jpeg, size_t len) {
    mh85_err_t err = MH85_ERR_NOT_CONNECTED;
    mh85_usb_ops_t ops = make_ops();

    if (xSemaphoreTake(s_ctx.io_lock, pdMS_TO_TICKS(5000)) == pdTRUE) {
        if (is_transfer_allowed(&s_ctx)) {
            err = mh85_preview_jpeg(&ops, jpeg, len);
        }
        xSemaphoreGive(s_ctx.io_lock);
    }
    return err;
}

mh85_err_t usb_yaesu_tx(uint32_t hold_ms) {
    mh85_err_t err = MH85_ERR_NOT_CONNECTED;
    mh85_usb_ops_t ops = make_ops();

    if (xSemaphoreTake(s_ctx.io_lock, pdMS_TO_TICKS(3000)) == pdTRUE) {
        if (is_transfer_allowed(&s_ctx)) {
            err = mh85_trigger_tx(&ops, hold_ms);
        }
        xSemaphoreGive(s_ctx.io_lock);
    }
    return err;
}

mh85_err_t usb_yaesu_send_and_tx(const uint8_t *jpeg, size_t len, uint32_t settle_ms, uint32_t hold_ms) {
    mh85_err_t err = MH85_ERR_NOT_CONNECTED;
    mh85_usb_ops_t ops = make_ops();

    if (xSemaphoreTake(s_ctx.io_lock, pdMS_TO_TICKS(10000)) == pdTRUE) {
        if (is_transfer_allowed(&s_ctx)) {
            err = mh85_send_and_tx(&ops, jpeg, len, settle_ms, hold_ms);
        }
        xSemaphoreGive(s_ctx.io_lock);
    }
    return err;
}
