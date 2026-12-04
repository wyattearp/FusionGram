#ifndef USB_HOST_YAESU_H
#define USB_HOST_YAESU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "mh85_protocol.h"

typedef struct {
    bool connected;
    bool verified;
    bool bypassed;
    uint16_t vid;
    uint16_t pid;
    uint16_t bcd_device;
    uint8_t dev_class;
    uint8_t dev_subclass;
    uint8_t dev_protocol;
} yaesu_dev_info_t;

esp_err_t usb_yaesu_init(void);
bool usb_yaesu_is_connected(void);
void usb_yaesu_get_dev_info(yaesu_dev_info_t *out);
void usb_yaesu_set_bypass(bool enabled);
mh85_err_t usb_yaesu_probe(mh85_status_t *out);
mh85_err_t usb_yaesu_preview(const uint8_t *jpeg, size_t len);
mh85_err_t usb_yaesu_tx(uint32_t hold_ms);
mh85_err_t usb_yaesu_send_and_tx(const uint8_t *jpeg, size_t len, uint32_t settle_ms, uint32_t hold_ms);

#endif /* USB_HOST_YAESU_H */
