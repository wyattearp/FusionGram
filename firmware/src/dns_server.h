#ifndef DNS_SERVER_H
#define DNS_SERVER_H

#include "esp_err.h"

/** Start a lightweight captive-portal DNS server resolving all A queries to 192.168.4.1. */
esp_err_t dns_server_start(void);

#endif /* DNS_SERVER_H */
