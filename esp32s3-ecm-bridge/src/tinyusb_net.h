/*
 * Local copy of esp_tinyusb's tinyusb_net.h (Apache-2.0, Espressif).
 * esp_tinyusb only compiles its tinyusb_net.c for NCM mode; we re-use the same
 * proven raw-bridge glue for ECM by shipping a trimmed copy in this project.
 */
#pragma once

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef esp_err_t (*tusb_net_rx_cb_t)(void *buffer, uint16_t len, void *ctx);
typedef void (*tusb_net_free_tx_cb_t)(void *buffer, void *ctx);
typedef void (*tusb_net_init_cb_t)(void *ctx);

typedef struct {
    uint8_t mac_addr[6];
    tusb_net_rx_cb_t on_recv_callback;
    tusb_net_free_tx_cb_t free_tx_buffer;
    tusb_net_init_cb_t on_init_callback;
    void *user_context;
} tinyusb_net_config_t;

esp_err_t tinyusb_net_init(const tinyusb_net_config_t *cfg);
esp_err_t tinyusb_net_send_sync(void *buffer, uint16_t len, void *buff_free_arg, TickType_t timeout);

#ifdef __cplusplus
}
#endif
