/*
 * ESP32-S3 USB-CDC-ECM  <->  WiFi (STA)  transparent L2 bridge.
 *
 * The panel binds this as a cdc_ether (ECM) device; the ESP forwards raw
 * ethernet frames between the USB net device (the panel) and the WiFi station
 * at L2.  The ESP has no IP of its own.  The panel's usb0 adopts the ESP's
 * WiFi-STA MAC (ECM iMACAddress string == that MAC), so the AP sees a single
 * MAC and accepts the bridged frames.
 *
 * esp_tinyusb only ships its net glue for NCM, so we provide our own ECM
 * descriptors here and the bridge glue in tinyusb_net.c.  The panel must use a
 * STATIC IP (its old-kernel udhcpc crashes in AF_PACKET, unrelated to this).
 */
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_check.h"
#include "nvs_flash.h"
#include "esp_mac.h"

#include "esp_wifi.h"
#include "esp_private/wifi.h"

#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tusb.h"

#include "tinyusb_net.h"
#include "wifi_creds.h"

static const char *TAG = "ECM_BRIDGE";

/* ----------------------------------------------------------------------- */
/* USB descriptors: a single, pure CDC-ECM configuration                   */
/* ----------------------------------------------------------------------- */
#define EPNUM_NET_NOTIF 0x81
#define EPNUM_NET_OUT   0x02
#define EPNUM_NET_IN    0x82

enum { ITF_NUM_CDC = 0, ITF_NUM_CDC_DATA, ITF_NUM_TOTAL };
#define MAIN_CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_CDC_ECM_DESC_LEN)

enum {
    STRID_LANGID = 0,
    STRID_MANUFACTURER,
    STRID_PRODUCT,
    STRID_SERIAL,
    STRID_INTERFACE,
    STRID_MAC,
    STRID_COUNT
};

static const tusb_desc_device_t s_dev_desc = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    .bDeviceClass       = TUSB_CLASS_MISC,
    .bDeviceSubClass    = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol    = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = 0x303A,   /* Espressif */
    .idProduct          = 0x4100,
    .bcdDevice          = 0x0100,
    .iManufacturer      = STRID_MANUFACTURER,
    .iProduct           = STRID_PRODUCT,
    .iSerialNumber      = STRID_SERIAL,
    .bNumConfigurations = 1,
};

static const uint8_t s_fs_cfg[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, MAIN_CONFIG_TOTAL_LEN, 0, 500),
    TUD_CDC_ECM_DESCRIPTOR(ITF_NUM_CDC, STRID_INTERFACE, STRID_MAC,
                           EPNUM_NET_NOTIF, 64, EPNUM_NET_OUT, EPNUM_NET_IN, 64,
                           CFG_TUD_NET_MTU),
};

static const char s_langid[2] = { 0x09, 0x04 };   /* 0x0409 English (US) */
static char s_mac_str[13];                         /* 12 hex digits */
static const char *s_strings[STRID_COUNT];

/* ----------------------------------------------------------------------- */
/* Bridge                                                                  */
/* ----------------------------------------------------------------------- */

/* USB -> WiFi : a frame from the panel; inject it on the STA link. */
static esp_err_t usb_recv_callback(void *buffer, uint16_t len, void *ctx)
{
    bool *is_wifi_connected = ctx;
    if (*is_wifi_connected) {
        esp_wifi_internal_tx(WIFI_IF_STA, buffer, len);
    }
    return ESP_OK;
}

static void wifi_pkt_free(void *eb, void *ctx)
{
    (void) ctx;
    esp_wifi_internal_free_rx_buffer(eb);
}

/* WiFi -> USB : a frame from the STA link; hand it to the panel. */
static esp_err_t pkt_wifi2usb(void *buffer, uint16_t len, void *eb)
{
    if (tinyusb_net_send_sync(buffer, len, eb, pdMS_TO_TICKS(100)) != ESP_OK) {
        esp_wifi_internal_free_rx_buffer(eb);
    }
    return ESP_OK;
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    bool *is_connected = arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi disconnected, reconnecting...");
        *is_connected = false;
        esp_wifi_internal_reg_rxcb(WIFI_IF_STA, NULL);
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        ESP_LOGI(TAG, "WiFi connected -> bridge RX hooked");
        esp_wifi_internal_reg_rxcb(WIFI_IF_STA, pkt_wifi2usb);
        *is_connected = true;
    }
}

static esp_err_t start_wifi(bool *is_connected)
{
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), TAG, "wifi init");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                        wifi_event_handler, is_connected), TAG, "evt");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_ps(WIFI_PS_NONE), TAG, "ps");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");

    wifi_config_t wc = { 0 };
    strlcpy((char *)wc.sta.ssid, WIFI_SSID, sizeof(wc.sta.ssid));
    strlcpy((char *)wc.sta.password, WIFI_PASS, sizeof(wc.sta.password));
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &wc), TAG, "cfg");
    ESP_LOGI(TAG, "connecting to SSID \"%s\"", WIFI_SSID);
    return esp_wifi_connect();
}

void app_main(void)
{
    static bool s_is_wifi_connected = false;   /* static: used after return */

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_LOGI(TAG, "USB-ECM <-> WiFi bridge starting");

    /* Build string table; MAC string == WiFi STA MAC (host adopts it). */
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_mac_str, sizeof(s_mac_str), "%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    s_strings[STRID_LANGID]       = s_langid;
    s_strings[STRID_MANUFACTURER] = "DIY";
    s_strings[STRID_PRODUCT]      = "Panel ECM Bridge";
    s_strings[STRID_SERIAL]       = "0001";
    s_strings[STRID_INTERFACE]    = "USB ECM";
    s_strings[STRID_MAC]          = s_mac_str;
    ESP_LOGI(TAG, "ECM/WiFi MAC: %s", s_mac_str);

    tinyusb_config_t tusb_cfg = TINYUSB_DEFAULT_CONFIG();
    tusb_cfg.descriptor.device            = &s_dev_desc;
    tusb_cfg.descriptor.full_speed_config = s_fs_cfg;
    tusb_cfg.descriptor.string            = s_strings;
    tusb_cfg.descriptor.string_count      = STRID_COUNT;
    ESP_ERROR_CHECK(tinyusb_driver_install(&tusb_cfg));

    tinyusb_net_config_t net_config = {
        .on_recv_callback = usb_recv_callback,
        .free_tx_buffer   = wifi_pkt_free,
        .user_context     = &s_is_wifi_connected,
    };
    memcpy(net_config.mac_addr, mac, 6);
    ESP_ERROR_CHECK(tinyusb_net_init(&net_config));

    ESP_ERROR_CHECK(start_wifi(&s_is_wifi_connected));
    ESP_LOGI(TAG, "bridge up (USB-ECM + WiFi STA)");

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        ESP_LOGI(TAG, "alive; wifi_connected=%d", s_is_wifi_connected);
    }
}
