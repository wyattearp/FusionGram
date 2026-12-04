#include "mh85_protocol.h"

#include <string.h>

static bool find_sof0_dims(const uint8_t *data, size_t len, uint16_t *w_out, uint16_t *h_out) {
    bool found = false;
    size_t pos = 2; /* skip SOI 0xFF 0xD8 */

    while (pos + 4 <= len && !found) {
        if (data[pos] != 0xFFU) {
            break;
        }
        while (pos < len && data[pos] == 0xFFU) {
            pos++;
        }
        if (pos >= len) {
            break;
        }
        uint8_t marker = data[pos++];
        if (marker == 0xD9U || marker == 0xDAU) {
            break; /* EOI or SOS reached without SOF0 */
        }
        if (pos + 2 > len) {
            break;
        }
        uint16_t seg_len = (uint16_t)((data[pos] << 8) | data[pos + 1]);
        if (seg_len < 2 || pos + seg_len > len) {
            break;
        }
        if (marker == 0xC0U && seg_len >= 7) {
            *h_out = (uint16_t)((data[pos + 3] << 8) | data[pos + 4]);
            *w_out = (uint16_t)((data[pos + 5] << 8) | data[pos + 6]);
            found = true;
        } else {
            pos += seg_len;
        }
    }
    return found;
}

mh85_err_t mh85_validate_jpeg(const uint8_t *data, size_t len, mh85_jpeg_info_t *info_out) {
    mh85_err_t err = MH85_OK;
    uint16_t w = 0;
    uint16_t h = 0;

    if (data == NULL) {
        err = MH85_ERR_INVALID_ARG;
    } else if (len < 4 || len > MH85_MAX_JPEG_BYTES) {
        err = MH85_ERR_JPEG_SIZE;
    } else if (data[0] != 0xFFU || data[1] != 0xD8U ||
               data[len - 2] != 0xFFU || data[len - 1] != 0xD9U) {
        err = MH85_ERR_JPEG_MARKERS;
    } else if (!find_sof0_dims(data, len, &w, &h) || w == 0 || h == 0) {
        err = MH85_ERR_JPEG_SOF0;
    } else if (info_out != NULL) {
        info_out->width = w;
        info_out->height = h;
        info_out->length = len;
    }
    return err;
}

mh85_err_t mh85_probe(const mh85_usb_ops_t *ops, mh85_status_t *status_out) {
    mh85_err_t err = MH85_OK;
    uint8_t qual = 0;
    uint8_t rpt[64];

    memset(rpt, 0, sizeof(rpt));
    if (ops == NULL || status_out == NULL || ops->ctrl_in == NULL || ops->int_in == NULL) {
        err = MH85_ERR_INVALID_ARG;
    } else {
        status_out->connected = false;
        status_out->quality = 0;
        status_out->resolution = 0;

        int q_rc = ops->ctrl_in(ops->ctx, MH85_REQ_GET_QUALITY, 0, 0, &qual, 1);
        int i_rc = (q_rc >= 1) ? ops->int_in(ops->ctx, rpt, sizeof(rpt), 1000) : -1;
        if (q_rc < 1 || i_rc < 3) {
            err = MH85_ERR_USB_IO;
        } else {
            status_out->connected = true;
            status_out->quality = qual;
            status_out->resolution = rpt[1];
        }
    }
    return err;
}

static mh85_err_t stream_jpeg_raw(const mh85_usb_ops_t *ops, const uint8_t *jpeg, size_t len) {
    mh85_err_t err = MH85_OK;
    uint16_t w_val = (uint16_t)(len & 0xFFFFU);
    uint16_t w_idx = (uint16_t)((len >> 16) & 0xFFU);

    if (ops->bus_reset != NULL && ops->bus_reset(ops->ctx) != 0) {
        err = MH85_ERR_USB_IO;
    }
    if (err == MH85_OK && ops->ctrl_out(ops->ctx, MH85_REQ_START_JPEG, w_val, w_idx) != 0) {
        err = MH85_ERR_USB_IO;
    }
    for (size_t off = 0; err == MH85_OK && off < len; off += MH85_BULK_CHUNK_SIZE) {
        size_t rem = len - off;
        uint16_t chunk = (uint16_t)(rem > MH85_BULK_CHUNK_SIZE ? MH85_BULK_CHUNK_SIZE : rem);
        if (ops->bulk_out(ops->ctx, jpeg + off, chunk, 2000) != (int)chunk) {
            err = MH85_ERR_USB_IO;
        }
    }
    if (err == MH85_OK && ops->ctrl_out(ops->ctx, MH85_REQ_END_JPEG, 0, 0) != 0) {
        err = MH85_ERR_USB_IO;
    }
    return err;
}

static mh85_err_t pulse_tx_raw(const mh85_usb_ops_t *ops, uint32_t hold_ms) {
    mh85_err_t err = MH85_OK;

    if (ops->ctrl_out(ops->ctx, MH85_REQ_TX_TRIGGER, 1, 0) != 0) {
        err = MH85_ERR_USB_IO;
    } else {
        if (ops->delay_ms != NULL && hold_ms > 0) {
            ops->delay_ms(ops->ctx, hold_ms);
        }
        if (ops->ctrl_out(ops->ctx, MH85_REQ_TX_TRIGGER, 0, 0) != 0) {
            err = MH85_ERR_USB_IO;
        }
    }
    return err;
}

mh85_err_t mh85_preview_jpeg(const mh85_usb_ops_t *ops, const uint8_t *jpeg, size_t len) {
    mh85_err_t err = MH85_OK;

    if (ops == NULL || ops->ctrl_out == NULL || ops->bulk_out == NULL) {
        err = MH85_ERR_INVALID_ARG;
    } else {
        err = mh85_validate_jpeg(jpeg, len, NULL);
    }
    if (err == MH85_OK) {
        err = stream_jpeg_raw(ops, jpeg, len);
    }
    return err;
}

mh85_err_t mh85_trigger_tx(const mh85_usb_ops_t *ops, uint32_t hold_ms) {
    mh85_err_t err = MH85_OK;

    if (ops == NULL || ops->ctrl_out == NULL) {
        err = MH85_ERR_INVALID_ARG;
    } else {
        err = pulse_tx_raw(ops, hold_ms);
    }
    return err;
}

mh85_err_t mh85_send_and_tx(const mh85_usb_ops_t *ops, const uint8_t *jpeg, size_t len,
                            uint32_t settle_ms, uint32_t hold_ms) {
    mh85_err_t err = mh85_preview_jpeg(ops, jpeg, len);

    if (err == MH85_OK) {
        if (ops->delay_ms != NULL && settle_ms > 0) {
            ops->delay_ms(ops->ctx, settle_ms);
        }
        err = pulse_tx_raw(ops, hold_ms);
    }
    return err;
}
