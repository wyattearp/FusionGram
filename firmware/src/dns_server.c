#include "dns_server.h"

#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

static const char *TAG = "dns_portal";

#define DNS_PORT       53
#define DNS_MAX_PACKET 512

static size_t build_dns_reply(const uint8_t *req, size_t req_len, uint8_t *resp, size_t resp_cap) {
    size_t out_len = 0;

    if (req_len >= 12 && req_len + 16 <= resp_cap) {
        uint16_t qdcount = (uint16_t)((req[4] << 8) | req[5]);
        if (qdcount >= 1) {
            /* Locate end of first QNAME */
            size_t pos = 12;
            while (pos < req_len && req[pos] != 0) {
                uint8_t label_len = req[pos];
                if ((label_len & 0xC0U) != 0 || pos + 1 + label_len >= req_len) {
                    pos = req_len;
                    break;
                }
                pos += 1 + label_len;
            }
            if (pos + 5 <= req_len) {
                pos += 1; /* skip null label */
                uint16_t qtype = (uint16_t)((req[pos] << 8) | req[pos + 1]);
                uint16_t qclass = (uint16_t)((req[pos + 2] << 8) | req[pos + 3]);
                size_t hdr_q_len = pos + 4;

                memcpy(resp, req, hdr_q_len);
                resp[2] = 0x81; /* QR=1 (response), AA=0, RD=1 */
                resp[3] = 0x80; /* RA=1, RCODE=0 (NOERROR) */
                resp[4] = 0x00;
                resp[5] = 0x01; /* QDCOUNT=1 */
                resp[6] = 0x00;
                resp[7] = (qtype == 1 && qclass == 1) ? 0x01 : 0x00; /* ANCOUNT=1 for A/IN */
                resp[8] = 0x00;
                resp[9] = 0x00;
                resp[10] = 0x00;
                resp[11] = 0x00;
                out_len = hdr_q_len;

                if (qtype == 1 && qclass == 1) {
                    static const uint8_t ans_tail[16] = {
                        0xC0, 0x0C,             /* Name ptr -> offset 12 */
                        0x00, 0x01,             /* Type A */
                        0x00, 0x01,             /* Class IN */
                        0x00, 0x00, 0x00, 0x3C, /* TTL 60s */
                        0x00, 0x04,             /* RDLENGTH 4 */
                        192, 168, 4, 1          /* 192.168.4.1 */
                    };
                    memcpy(resp + out_len, ans_tail, sizeof(ans_tail));
                    out_len += sizeof(ans_tail);
                }
            }
        }
    }
    return out_len;
}

static void dns_task(void *arg) {
    (void)arg;
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "Failed to create DNS socket");
        vTaskDelete(NULL);
        return;
    }

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(DNS_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "Failed to bind DNS port 53");
        close(sock);
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "Captive DNS listening on UDP :53 -> 192.168.4.1");
    uint8_t rx[DNS_MAX_PACKET];
    uint8_t tx[DNS_MAX_PACKET];

    while (true) {
        struct sockaddr_in client = {0};
        socklen_t client_len = sizeof(client);
        int n = recvfrom(sock, rx, sizeof(rx), 0, (struct sockaddr *)&client, &client_len);
        if (n > 0) {
            size_t reply_len = build_dns_reply(rx, (size_t)n, tx, sizeof(tx));
            if (reply_len > 0) {
                sendto(sock, tx, reply_len, 0, (struct sockaddr *)&client, client_len);
            }
        }
    }
}

esp_err_t dns_server_start(void) {
    BaseType_t ok = xTaskCreatePinnedToCore(dns_task, "dns_portal", 3072, NULL, 3, NULL, 0);
    return (ok == pdPASS) ? ESP_OK : ESP_ERR_NO_MEM;
}
