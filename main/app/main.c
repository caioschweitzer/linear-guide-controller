#include "sdkconfig.h"
#include "app_controller.h"

#if defined(CONFIG_MODBUS_TRANSPORT_WIZ_TCP)
#include "wiz_eth.h"
#include "modbus_tcp.h"

static wiz_eth_t s_wiz_eth;
static modbus_tcp_t s_modbus_tcp;
#else
#include "modbus_rtu.h"

static modbus_rtu_t s_modbus_rtu;
#endif

static app_controller_t g_app;

void app_main(void) {
    modbus_if_t *mb_if = NULL;

#if defined(CONFIG_MODBUS_TRANSPORT_WIZ_TCP)
    wiz_eth_config_t eth_cfg = {
        .spi_host = SPI2_HOST,
        .sclk_pin = APP_PIN_ETH_SCLK,
        .mosi_pin = APP_PIN_ETH_MOSI,
        .miso_pin = APP_PIN_ETH_MISO,
        .cs_pin = APP_PIN_ETH_CS,
        .rst_pin = APP_PIN_ETH_RST,
        .int_pin = APP_PIN_ETH_INT,
        .clock_mhz = APP_ETH_SPI_CLOCK_MHZ,
        .static_ip = CONFIG_WIZ_ETH_STATIC_IP,
        .netmask = CONFIG_WIZ_ETH_STATIC_NETMASK,
        .gw = CONFIG_WIZ_ETH_STATIC_GW,
    };
    wiz_eth_create(&s_wiz_eth, &eth_cfg);
    s_wiz_eth.init(&s_wiz_eth);

    modbus_tcp_create(&s_modbus_tcp, s_wiz_eth.get_netif(&s_wiz_eth),
                      MB_DEFAULT_SLAVE_ADDR, (uint16_t)CONFIG_MODBUS_TCP_PORT);
    mb_if = &s_modbus_tcp.iface;
#else
    modbus_rtu_create(&s_modbus_rtu, MB_DEFAULT_SLAVE_ADDR, MB_DEFAULT_BAUDRATE);
    mb_if = &s_modbus_rtu.iface;
#endif

    app_controller_create(&g_app, mb_if);
    g_app.init(&g_app);
    g_app.start(&g_app);
}
