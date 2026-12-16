#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "usb_host_yaesu.h"
#include "wifi_ap_web.h"

static const char *TAG = "fusiongram";

void app_main(void) {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    ESP_LOGI(TAG, "Starting FusionGram ESP32-S3 (FTM-300D USB Host + SoftAP Web UI)");
    /* Let J2180 VBUS and the radio head unit finish ramping before USB/Wi-Fi spikes. */
    vTaskDelay(pdMS_TO_TICKS(1500));
    ESP_ERROR_CHECK(usb_yaesu_init());
    ESP_ERROR_CHECK(wifi_ap_web_start());
}
