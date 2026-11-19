#include "display.h"
#include "timer.h"
#include <string.h>

#define LCD_RS (1 << 0)
#define LCD_RW (0 << 1)
#define LCD_EN (1 << 2)
#define LCD_BL (1 << 3)

static bool lcd_write_byte(display_t *self, uint8_t val) {
    return self->i2c.write_bytes(&self->i2c, &val, 1);
}

static bool lcd_strobe(display_t *self, uint8_t data) {
    if (!lcd_write_byte(self, data | LCD_EN)) return false;
    delay_us(10);
    if (!lcd_write_byte(self, data & ~LCD_EN)) return false;
    delay_us(50);
    return true;
}

static bool lcd_write_nibble(display_t *self, uint8_t nibble, uint8_t rs) {
    uint8_t data = (nibble & 0xF0) | rs | LCD_BL;
    if (!lcd_write_byte(self, data)) return false;
    return lcd_strobe(self, data);
}

static bool lcd_send_cmd(display_t *self, uint8_t cmd) {
    if (!lcd_write_nibble(self, cmd & 0xF0, 0)) return false;
    if (!lcd_write_nibble(self, (cmd << 4) & 0xF0, 0)) return false;
    if (cmd == 0x01 || cmd == 0x02) {
        delay_us(2000);
    }
    return true;
}

static bool lcd_send_data(display_t *self, uint8_t data) {
    if (!lcd_write_nibble(self, data & 0xF0, LCD_RS)) return false;
    return lcd_write_nibble(self, (data << 4) & 0xF0, LCD_RS);
}

static bool lcd_hw_handshake(display_t *self) {
    delay_us(15000);
    if (!lcd_write_nibble(self, 0x30, 0)) return false;
    delay_us(4500);
    if (!lcd_write_nibble(self, 0x30, 0)) return false;
    delay_us(150);
    if (!lcd_write_nibble(self, 0x30, 0)) return false;
    delay_us(150);
    if (!lcd_write_nibble(self, 0x20, 0)) return false;
    delay_us(150);

    if (!lcd_send_cmd(self, 0x28)) return false; // 2 lines, 5x8 font
    if (!lcd_send_cmd(self, 0x0C)) return false; // Display ON, Cursor OFF
    if (!lcd_send_cmd(self, 0x01)) return false; // Clear Display
    delay_us(2000);
    if (!lcd_send_cmd(self, 0x06)) return false; // Entry Mode Set
    return true;
}

static esp_err_t display_init_impl(display_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;

    esp_err_t err = self->i2c.init(&self->i2c);
    if (err != ESP_OK) {
        self->is_connected = false;
        return err;
    }

    self->is_connected = lcd_hw_handshake(self);
    return ESP_OK;
}

static bool display_write_lines_impl(display_t *self, const char *line1, const char *line2, uint32_t now_ms) {
    if (!self || !line1 || !line2) return false;

    if (!self->is_connected) {
        if ((now_ms - self->last_reconnect_ms) >= 2000) {
            self->last_reconnect_ms = now_ms;
            self->is_connected = lcd_hw_handshake(self);
        }
        if (!self->is_connected) return false;
    }

    if (!lcd_send_cmd(self, 0x80)) {
        self->is_connected = false;
        return false;
    }
    for (int i = 0; i < 16; i++) {
        uint8_t ch = (line1[i] != '\0') ? (uint8_t)line1[i] : ' ';
        if (!lcd_send_data(self, ch)) {
            self->is_connected = false;
            return false;
        }
    }

    if (!lcd_send_cmd(self, 0xC0)) {
        self->is_connected = false;
        return false;
    }
    for (int i = 0; i < 16; i++) {
        uint8_t ch = (line2[i] != '\0') ? (uint8_t)line2[i] : ' ';
        if (!lcd_send_data(self, ch)) {
            self->is_connected = false;
            return false;
        }
    }

    strncpy(self->line1_cache, line1, 16);
    self->line1_cache[16] = '\0';
    strncpy(self->line2_cache, line2, 16);
    self->line2_cache[16] = '\0';
    self->last_update_ms = now_ms;
    return true;
}

void display_create(display_t *self, int sda_pin, int scl_pin, uint8_t i2c_addr, uint32_t clk_speed_hz) {
    if (!self) return;
    i2c_create(&self->i2c, sda_pin, scl_pin, i2c_addr, clk_speed_hz);
    self->is_connected = false;
    self->last_reconnect_ms = 0;
    self->last_update_ms = 0;
    memset(self->line1_cache, 0, sizeof(self->line1_cache));
    memset(self->line2_cache, 0, sizeof(self->line2_cache));

    self->init = display_init_impl;
    self->write_lines = display_write_lines_impl;
}
