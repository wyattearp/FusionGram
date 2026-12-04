#ifndef MH85_PROTOCOL_H
#define MH85_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MH85_YAESU_VID        0x26AAU
#define MH85_FTM300D_PID      0x0000U
#define MH85_EP_BULK_OUT      0x02U
#define MH85_EP_INT_IN        0x81U
#define MH85_BULK_CHUNK_SIZE  64U
#define MH85_MAX_JPEG_BYTES   (0x14000U - 1U) /* 81,919 bytes hard cap in FTM-300D */

#define MH85_REQ_START_JPEG   0xD1U
#define MH85_REQ_END_JPEG     0xD2U
#define MH85_REQ_TX_TRIGGER   0xD3U
#define MH85_REQ_GET_QUALITY  0xD4U

typedef enum {
    MH85_OK = 0,
    MH85_ERR_INVALID_ARG = -1,
    MH85_ERR_JPEG_SIZE = -2,
    MH85_ERR_JPEG_MARKERS = -3,
    MH85_ERR_JPEG_SOF0 = -4,
    MH85_ERR_NOT_CONNECTED = -5,
    MH85_ERR_USB_IO = -6,
} mh85_err_t;

typedef struct {
    bool connected;
    uint8_t quality;
    uint8_t resolution;
} mh85_status_t;

typedef struct {
    uint16_t width;
    uint16_t height;
    size_t length;
} mh85_jpeg_info_t;

typedef struct {
    void *ctx;
    int (*bus_reset)(void *ctx);
    int (*ctrl_in)(void *ctx, uint8_t b_req, uint16_t w_val, uint16_t w_idx, uint8_t *buf, uint16_t len);
    int (*ctrl_out)(void *ctx, uint8_t b_req, uint16_t w_val, uint16_t w_idx);
    int (*int_in)(void *ctx, uint8_t *buf, uint16_t len, uint32_t timeout_ms);
    int (*bulk_out)(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms);
    void (*delay_ms)(void *ctx, uint32_t ms);
} mh85_usb_ops_t;

mh85_err_t mh85_validate_jpeg(const uint8_t *data, size_t len, mh85_jpeg_info_t *info_out);
mh85_err_t mh85_probe(const mh85_usb_ops_t *ops, mh85_status_t *status_out);
mh85_err_t mh85_preview_jpeg(const mh85_usb_ops_t *ops, const uint8_t *jpeg, size_t len);
mh85_err_t mh85_trigger_tx(const mh85_usb_ops_t *ops, uint32_t hold_ms);
mh85_err_t mh85_send_and_tx(const mh85_usb_ops_t *ops, const uint8_t *jpeg, size_t len,
                            uint32_t settle_ms, uint32_t hold_ms);

#ifdef __cplusplus
}
#endif

#endif /* MH85_PROTOCOL_H */
