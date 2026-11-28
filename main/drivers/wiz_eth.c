#include "wiz_eth.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_eth_mac_w5500.h"
#include "esp_eth_phy_w5500.h"
#include "esp_event.h"
#include "esp_log.h"

static const char *TAG = "WIZ_ETH";

static void wiz_eth_event_handler(void *arg, esp_event_base_t event_base,
                                  int32_t event_id, void *event_data) {
    wiz_eth_t *self = (wiz_eth_t *)arg;
    if (!self) return;

    if (event_base == ETH_EVENT) {
        if (event_id == ETHERNET_EVENT_CONNECTED) {
            self->link_up = true;
            ESP_LOGI(TAG, "Ethernet Link Up");
        } else if (event_id == ETHERNET_EVENT_DISCONNECTED) {
            self->link_up = false;
            ESP_LOGI(TAG, "Ethernet Link Down");
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_ETH_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Static IP assigned: " IPSTR " (Netmask: " IPSTR ", GW: " IPSTR ")",
                 IP2STR(&event->ip_info.ip), IP2STR(&event->ip_info.netmask),
                 IP2STR(&event->ip_info.gw));
    }
}

static esp_err_t wiz_eth_init_impl(wiz_eth_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;
    if (self->is_initialized) return ESP_OK;

    // 1. Hardware reset WIZ550io (50 ms LOW -> 500 ms settle)
    esp_err_t err = self->rst_dio.init(&self->rst_dio);
    if (err != ESP_OK) return err;
    self->rst_dio.write(&self->rst_dio, false);
    vTaskDelay(pdMS_TO_TICKS(50));
    self->rst_dio.write(&self->rst_dio, true);
    vTaskDelay(pdMS_TO_TICKS(500));

    // 2. Initialize SPI2 bus via HAL
    err = self->spi.init(&self->spi);
    if (err != ESP_OK) return err;

    // 3. Ensure ISR service, netif, and default event loop are ready
    err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    // 4. Configure W5500 SPI MAC & PHY
    spi_device_interface_config_t devcfg = {
        .mode = 0,
        .clock_speed_hz = (int)(self->config.clock_mhz * 1000 * 1000),
        .spics_io_num = self->config.cs_pin,
        .queue_size = 20,
    };

    eth_w5500_config_t w5500_config = ETH_W5500_DEFAULT_CONFIG(self->config.spi_host, &devcfg);
    w5500_config.int_gpio_num = self->config.int_pin;

    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    phy_config.reset_gpio_num = -1; // Already reset via rst_dio

    esp_eth_mac_t *mac = esp_eth_mac_new_w5500(&w5500_config, &mac_config);
    esp_eth_phy_t *phy = esp_eth_phy_new_w5500(&phy_config);
    if (!mac || !phy) return ESP_FAIL;

    esp_eth_config_t eth_config = ETH_DEFAULT_CONFIG(mac, phy);
    err = esp_eth_driver_install(&eth_config, &self->eth_handle);
    if (err != ESP_OK) return err;

    uint8_t eth_mac_addr[6] = {0x02, 0x00, 0x00, 0x12, 0x34, 0x56};
    err = esp_eth_ioctl(self->eth_handle, ETH_CMD_S_MAC_ADDR, eth_mac_addr);
    if (err != ESP_OK) return err;

    // 5. Attach esp_netif and apply static IPv4 configuration
    esp_netif_config_t netif_cfg = ESP_NETIF_DEFAULT_ETH();
    self->netif = esp_netif_new(&netif_cfg);
    if (!self->netif) return ESP_FAIL;

    esp_eth_netif_glue_handle_t glue = esp_eth_new_netif_glue(self->eth_handle);
    err = esp_netif_attach(self->netif, glue);
    if (err != ESP_OK) return err;

    err = esp_netif_dhcpc_stop(self->netif);
    if (err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) return err;

    esp_netif_ip_info_t ip_info = {0};
    ip_info.ip.addr = esp_ip4addr_aton(self->config.static_ip);
    ip_info.netmask.addr = esp_ip4addr_aton(self->config.netmask);
    ip_info.gw.addr = esp_ip4addr_aton(self->config.gw);
    err = esp_netif_set_ip_info(self->netif, &ip_info);
    if (err != ESP_OK) return err;

    ESP_LOGI(TAG, "Static IP configured: %s / %s (GW: %s)",
             self->config.static_ip, self->config.netmask, self->config.gw);

    esp_event_handler_instance_register(ETH_EVENT, ESP_EVENT_ANY_ID,
                                        &wiz_eth_event_handler, self, NULL);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_ETH_GOT_IP,
                                        &wiz_eth_event_handler, self, NULL);

    err = esp_eth_start(self->eth_handle);
    if (err == ESP_OK) {
        self->is_initialized = true;
    }
    return err;
}

static esp_netif_t *wiz_eth_get_netif_impl(wiz_eth_t *self) {
    return self ? self->netif : NULL;
}

static bool wiz_eth_is_link_up_impl(wiz_eth_t *self) {
    return self ? self->link_up : false;
}

void wiz_eth_create(wiz_eth_t *self, const wiz_eth_config_t *config) {
    if (!self || !config) return;
    memset(self, 0, sizeof(*self));

    self->config = *config;
    spi_create(&self->spi, config->spi_host, config->sclk_pin, config->mosi_pin, config->miso_pin);
    dio_create(&self->rst_dio, config->rst_pin, DIO_OUTPUT, DIO_PULL_NONE, DIO_INTR_NONE);

    self->init = wiz_eth_init_impl;
    self->get_netif = wiz_eth_get_netif_impl;
    self->is_link_up = wiz_eth_is_link_up_impl;
}
