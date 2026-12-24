/*
 * Raw USB-network bridge glue for ECM, adapted from esp_tinyusb's tinyusb_net.c
 * (Apache-2.0, Espressif).  Changes vs. the original:
 *   - dropped the NCM-only descriptor-string calls (tusb_get_mac_string_id /
 *     tinyusb_descriptors_set_string); the ECM MAC comes from our own string
 *     descriptor instead;
 *   - defines the ECM/RNDIS device-side MAC (tud_network_mac_address), which
 *     the TinyUSB net class declares extern and the application must provide.
 */
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/event_groups.h"
#include <string.h>
#include "esp_log.h"
#include "esp_check.h"

#include "tusb.h"
#include "device/usbd_pvt.h"   /* usbd_defer_func */
#include "tinyusb_net.h"

#define MAC_ADDR_LEN 6

/* Device-side MAC required by TinyUSB's ECM/RNDIS class (extern there). */
uint8_t tud_network_mac_address[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 };

typedef struct packet {
    void *buffer;
    void *buff_free_arg;
    uint16_t len;
    esp_err_t result;
} packet_t;

struct net_handle {
    bool initialized;
    SemaphoreHandle_t buffer_sema;
    EventGroupHandle_t tx_flags;
    tusb_net_rx_cb_t rx_cb;
    tusb_net_free_tx_cb_t tx_buff_free_cb;
    tusb_net_init_cb_t init_cb;
    void *ctx;
    packet_t *packet_to_send;
};

static const int TX_FINISHED_BIT = BIT0;
static struct net_handle s_net_obj = { 0 };
static const char *TAG = "tusb_net_ecm";

static void do_send_sync(void *ctx)
{
    (void) ctx;
    if (xSemaphoreTake(s_net_obj.buffer_sema, 0) != pdTRUE || s_net_obj.packet_to_send == NULL) {
        return;
    }
    packet_t *packet = s_net_obj.packet_to_send;
    if (tud_network_can_xmit(packet->len)) {
        tud_network_xmit(packet, packet->len);
        packet->result = ESP_OK;
    } else {
        packet->result = ESP_FAIL;
    }
    xSemaphoreGive(s_net_obj.buffer_sema);
    xEventGroupSetBits(s_net_obj.tx_flags, TX_FINISHED_BIT);
}

esp_err_t tinyusb_net_init(const tinyusb_net_config_t *cfg)
{
    ESP_RETURN_ON_FALSE(s_net_obj.initialized == false, ESP_ERR_INVALID_STATE, TAG, "already initialized");

    s_net_obj.rx_cb = cfg->on_recv_callback;
    s_net_obj.init_cb = cfg->on_init_callback;
    s_net_obj.tx_buff_free_cb = cfg->free_tx_buffer;
    s_net_obj.ctx = cfg->user_context;

    /* device-side MAC = provided MAC (host side gets it via the ECM string). */
    memcpy(tud_network_mac_address, cfg->mac_addr, MAC_ADDR_LEN);

    s_net_obj.initialized = true;
    return ESP_OK;
}

esp_err_t tinyusb_net_send_sync(void *buffer, uint16_t len, void *buff_free_arg, TickType_t timeout)
{
    if (!tud_mounted()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_net_obj.tx_flags) {
        s_net_obj.tx_flags = xEventGroupCreate();
        ESP_RETURN_ON_FALSE(s_net_obj.tx_flags, ESP_ERR_NO_MEM, TAG, "no evt flags");
    }
    if (!s_net_obj.buffer_sema) {
        s_net_obj.buffer_sema = xSemaphoreCreateBinary();
        ESP_RETURN_ON_FALSE(s_net_obj.buffer_sema, ESP_ERR_NO_MEM, TAG, "no buf sema");
    }

    packet_t packet = {
        .buffer = buffer,
        .len = len,
        .buff_free_arg = buff_free_arg,
    };
    s_net_obj.packet_to_send = &packet;
    xSemaphoreGive(s_net_obj.buffer_sema);
    usbd_defer_func(do_send_sync, NULL, false);

    EventBits_t bits = xEventGroupWaitBits(s_net_obj.tx_flags, TX_FINISHED_BIT, pdTRUE, pdTRUE, timeout);
    xSemaphoreTake(s_net_obj.buffer_sema, portMAX_DELAY);
    s_net_obj.packet_to_send = NULL;
    if (bits & TX_FINISHED_BIT) {
        return packet.result;
    }
    return ESP_ERR_TIMEOUT;
}

/* ---- TinyUSB net class callbacks ---- */
bool tud_network_recv_cb(const uint8_t *src, uint16_t size)
{
    if (s_net_obj.rx_cb) {
        s_net_obj.rx_cb((void *)src, size, s_net_obj.ctx);
    }
    tud_network_recv_renew();
    return true;
}

uint16_t tud_network_xmit_cb(uint8_t *dst, void *ref, uint16_t arg)
{
    (void) arg;
    packet_t *packet = ref;
    memcpy(dst, packet->buffer, packet->len);
    if (s_net_obj.tx_buff_free_cb) {
        s_net_obj.tx_buff_free_cb(packet->buff_free_arg, s_net_obj.ctx);
    }
    return packet->len;
}

void tud_network_init_cb(void)
{
    if (s_net_obj.init_cb) {
        s_net_obj.init_cb(s_net_obj.ctx);
    }
}
