#include "timer.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"

uint32_t millis(void) {
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

uint64_t micros(void) {
    return (uint64_t)esp_timer_get_time();
}

void delay_us(uint32_t us) {
    esp_rom_delay_us(us);
}
