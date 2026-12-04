#include <string.h>
#include <unity.h>

#include "mh85_protocol.h"

/* Minimal valid baseline 320x240 JPEG (SOI + SOF0 + EOI) */
static const uint8_t SAMPLE_JPEG_320X240[] = {
    0xFF, 0xD8,                                                 /* SOI */
    0xFF, 0xC0, 0x00, 0x11, 0x08,                               /* SOF0, len=17, 8-bit */
    0x00, 0xF0, 0x01, 0x40,                                     /* 240 x 320 */
    0x03, 0x01, 0x22, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11, 0x01, /* 4:2:0 */
    0xFF, 0xD9,                                                 /* EOI */
};

typedef struct {
    bool connected;
    bool ready_gate;
    uint8_t quality;
    uint8_t resolution;
    int bus_resets;
    int d3_high_count;
    int d3_low_count;
    uint32_t total_delay_ms;
    uint32_t expected_len;
    uint8_t sram_buf[256];
    size_t sram_pos;
    bool rx_active;
    bool rx_complete;
} mock_ftm300d_t;

static int mock_bus_reset(void *ctx) {
    mock_ftm300d_t *m = (mock_ftm300d_t *)ctx;
    int rc = m->connected ? 0 : -1;
    if (rc == 0) {
        m->bus_resets++;
    }
    return rc;
}

static int mock_ctrl_in(void *ctx, uint8_t b_req, uint16_t w_val, uint16_t w_idx, uint8_t *buf, uint16_t len) {
    mock_ftm300d_t *m = (mock_ftm300d_t *)ctx;
    (void)w_val;
    (void)w_idx;
    int rc = -1;

    if (m->connected && b_req == MH85_REQ_GET_QUALITY && len >= 1) {
        buf[0] = m->quality;
        rc = 1;
    }
    return rc;
}

static int mock_ctrl_out(void *ctx, uint8_t b_req, uint16_t w_val, uint16_t w_idx) {
    mock_ftm300d_t *m = (mock_ftm300d_t *)ctx;
    int rc = -1;

    if (m->connected) {
        if (b_req == MH85_REQ_START_JPEG) {
            uint32_t req_len = (uint32_t)w_val | (((uint32_t)(w_idx & 0xFFU)) << 16);
            if (m->ready_gate && req_len < 0x14000U) {
                m->expected_len = req_len;
                m->sram_pos = 0;
                m->rx_active = true;
                m->rx_complete = false;
                rc = 0;
            }
        } else if (b_req == MH85_REQ_END_JPEG) {
            m->rx_active = false;
            m->rx_complete = true;
            rc = 0;
        } else if (b_req == MH85_REQ_TX_TRIGGER) {
            if (w_val != 0) {
                m->d3_high_count++;
            } else {
                m->d3_low_count++;
            }
            rc = 0;
        }
    }
    return rc;
}

static int mock_int_in(void *ctx, uint8_t *buf, uint16_t len, uint32_t timeout_ms) {
    mock_ftm300d_t *m = (mock_ftm300d_t *)ctx;
    (void)timeout_ms;
    int rc = -1;

    if (m->connected && len >= 3) {
        buf[0] = 0x01;
        buf[1] = m->resolution;
        buf[2] = m->quality;
        rc = 3;
    }
    return rc;
}

static int mock_bulk_out(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms) {
    mock_ftm300d_t *m = (mock_ftm300d_t *)ctx;
    (void)timeout_ms;
    int rc = -1;

    if (m->connected && m->rx_active && len <= MH85_BULK_CHUNK_SIZE &&
        m->sram_pos + len <= sizeof(m->sram_buf)) {
        memcpy(m->sram_buf + m->sram_pos, data, len);
        m->sram_pos += len;
        rc = (int)len;
    }
    return rc;
}

static void mock_delay_ms(void *ctx, uint32_t ms) {
    mock_ftm300d_t *m = (mock_ftm300d_t *)ctx;
    m->total_delay_ms += ms;
}

static mh85_usb_ops_t make_mock_ops(mock_ftm300d_t *m) {
    mh85_usb_ops_t ops = {
        .ctx = m,
        .bus_reset = mock_bus_reset,
        .ctrl_in = mock_ctrl_in,
        .ctrl_out = mock_ctrl_out,
        .int_in = mock_int_in,
        .bulk_out = mock_bulk_out,
        .delay_ms = mock_delay_ms,
    };
    return ops;
}

void setUp(void) {}
void tearDown(void) {}

void test_validate_jpeg_happy_320x240(void) {
    mh85_jpeg_info_t info = {0};
    mh85_err_t err = mh85_validate_jpeg(SAMPLE_JPEG_320X240, sizeof(SAMPLE_JPEG_320X240), &info);
    TEST_ASSERT_EQUAL(MH85_OK, err);
    TEST_ASSERT_EQUAL_UINT16(320, info.width);
    TEST_ASSERT_EQUAL_UINT16(240, info.height);
    TEST_ASSERT_EQUAL_UINT32(sizeof(SAMPLE_JPEG_320X240), info.length);
}

void test_validate_jpeg_sad_cases(void) {
    const uint8_t no_sof0[] = { 0xFF, 0xD8, 0xFF, 0xD9 };
    const uint8_t bad_soi[] = { 0x00, 0x00, 0xFF, 0xC0, 0xFF, 0xD9 };
    TEST_ASSERT_EQUAL(MH85_ERR_INVALID_ARG, mh85_validate_jpeg(NULL, 10, NULL));
    TEST_ASSERT_EQUAL(MH85_ERR_JPEG_SIZE, mh85_validate_jpeg(no_sof0, 2, NULL));
    TEST_ASSERT_EQUAL(MH85_ERR_JPEG_SIZE, mh85_validate_jpeg(no_sof0, 0x14000U, NULL));
    TEST_ASSERT_EQUAL(MH85_ERR_JPEG_MARKERS, mh85_validate_jpeg(bad_soi, sizeof(bad_soi), NULL));
    TEST_ASSERT_EQUAL(MH85_ERR_JPEG_SOF0, mh85_validate_jpeg(no_sof0, sizeof(no_sof0), NULL));
}

void test_probe_happy_and_sad(void) {
    mock_ftm300d_t radio = { .connected = true, .ready_gate = true, .quality = 90, .resolution = 0 };
    mh85_usb_ops_t ops = make_mock_ops(&radio);
    mh85_status_t st = {0};

    TEST_ASSERT_EQUAL(MH85_OK, mh85_probe(&ops, &st));
    TEST_ASSERT_TRUE(st.connected);
    TEST_ASSERT_EQUAL_UINT8(90, st.quality);
    TEST_ASSERT_EQUAL_UINT8(0, st.resolution);

    radio.connected = false;
    TEST_ASSERT_EQUAL(MH85_ERR_USB_IO, mh85_probe(&ops, &st));
    TEST_ASSERT_FALSE(st.connected);
}

void test_send_and_tx_happy(void) {
    mock_ftm300d_t radio = { .connected = true, .ready_gate = true, .quality = 90, .resolution = 0 };
    mh85_usb_ops_t ops = make_mock_ops(&radio);

    mh85_err_t err = mh85_send_and_tx(&ops, SAMPLE_JPEG_320X240, sizeof(SAMPLE_JPEG_320X240), 3500, 300);
    TEST_ASSERT_EQUAL(MH85_OK, err);
    TEST_ASSERT_EQUAL_INT(1, radio.bus_resets);
    TEST_ASSERT_TRUE(radio.rx_complete);
    TEST_ASSERT_EQUAL_UINT32(sizeof(SAMPLE_JPEG_320X240), radio.expected_len);
    TEST_ASSERT_EQUAL_UINT32(sizeof(SAMPLE_JPEG_320X240), radio.sram_pos);
    TEST_ASSERT_EQUAL_MEMORY(SAMPLE_JPEG_320X240, radio.sram_buf, sizeof(SAMPLE_JPEG_320X240));
    TEST_ASSERT_EQUAL_INT(1, radio.d3_high_count);
    TEST_ASSERT_EQUAL_INT(1, radio.d3_low_count);
    TEST_ASSERT_EQUAL_UINT32(3800, radio.total_delay_ms);
}

void test_preview_sad_radio_not_ready_stalls_d1(void) {
    mock_ftm300d_t radio = { .connected = true, .ready_gate = false, .quality = 90, .resolution = 0 };
    mh85_usb_ops_t ops = make_mock_ops(&radio);

    TEST_ASSERT_EQUAL(MH85_ERR_USB_IO, mh85_preview_jpeg(&ops, SAMPLE_JPEG_320X240, sizeof(SAMPLE_JPEG_320X240)));
    TEST_ASSERT_EQUAL_UINT32(0, radio.sram_pos);
    TEST_ASSERT_FALSE(radio.rx_complete);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_validate_jpeg_happy_320x240);
    RUN_TEST(test_validate_jpeg_sad_cases);
    RUN_TEST(test_probe_happy_and_sad);
    RUN_TEST(test_send_and_tx_happy);
    RUN_TEST(test_preview_sad_radio_not_ready_stalls_d1);
    return UNITY_END();
}
