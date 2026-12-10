#pragma once
#include <stdint.h>
#include <stddef.h>
typedef enum { ESP_RST_UNKNOWN, ESP_RST_POWERON, ESP_RST_EXT, ESP_RST_SW, ESP_RST_PANIC, ESP_RST_INT_WDT,
               ESP_RST_TASK_WDT, ESP_RST_WDT, ESP_RST_DEEPSLEEP, ESP_RST_BROWNOUT, ESP_RST_SDIO } esp_reset_reason_t;
typedef enum { ESP_MAC_WIFI_STA, ESP_MAC_WIFI_SOFTAP, ESP_MAC_BT, ESP_MAC_ETH } esp_mac_type_t;
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
esp_reset_reason_t esp_reset_reason();
esp_err_t esp_read_mac(uint8_t *mac, esp_mac_type_t type);
void esp_fill_random(void *buf, size_t len);
