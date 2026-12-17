# 03 — Classes (Estruturas OO-C / Python) e suas Relações

Este documento cataloga **todas** as estruturas orientadas a objetos (Padrão A) do firmware em C e todas as classes do supervisório em Python, detalhando atributos, construtores, métodos e relacionamentos (composição `*--`, agregação `o--`, realização `..|>`, dependência `..>`).

---

## 1. Diagrama UML Geral — Firmware (ESP32-S3)

```mermaid
classDiagram
    direction TB

    class app_controller_t {
        +guia_linear_t guia
        +modbus_if_t *modbus
        +display_t display
        +led_t led
        +botao_t btn_start
        +botao_t btn_emergency
        +botao_t btn_safety_enable
        +_Atomic uint16_t state
        +bool start_last_raw
        +bool start_stable
        +uint32_t start_last_change_ms
        +uint32_t last_lcd_refresh_ms
        +TaskHandle_t control_task_handle
        +TaskHandle_t supervision_task_handle
        +init(self) esp_err_t
        +start(self) void
        +request_state(self, new_state) bool
        +trigger_emergency(self) void
    }

    class guia_linear_t {
        +servo_motor_t servo
        +botao_t sensor_home
        +float max_travel_mm
        +float mm_per_pulse
        +float alpha_vel
        +float kp, ki, kd
        +float deadband_mm, alpha_d
        +blk_derivative_t st_vel_deriv
        +blk_ema_t st_vel_ema
        +blk_integrator_t st_pid_int
        +blk_derivative_t st_pid_d_deriv
        +blk_ema_t st_pid_d_ema
        +bool is_saturated
        +guia_mode_t mode
        +float setpoint_mm
        +float current_pos_mm
        +float current_vel_mm_s
        +bool routine_finished
        +portMUX_TYPE lock
        +bool is_initialized
        +init(self) esp_err_t
        +step(self, dt) void
        +set_setpoint(self, sp) void
        +set_pid_gains(self, kp, ki, kd) void
        +start_closed_loop(self) void
        +start_homing(self) void
        +stop_idle(self) void
        +emergency_stop(self) void
        +get_telemetry(self) guia_telemetry_t
    }

    class servo_motor_t {
        +motor_t motor
        +encoder_t encoder
        +bool is_initialized
        +init(self) esp_err_t
        +set_effort(self, effort_pct) esp_err_t
        +brake(self) esp_err_t
        +get_pulses(self) int32_t
        +zero_encoder(self) esp_err_t
        +get_effort(self) float
    }

    class motor_t {
        +pwm_t pwm
        +dio_t in1
        +dio_t in2
        +float current_effort
        +int last_direction
        +bool is_initialized
        +init(self) esp_err_t
        +set_effort(self, effort_pct) esp_err_t
        +brake(self) esp_err_t
    }

    class encoder_t {
        +pcnt_t pcnt
        +int8_t direction_sign
        +int32_t zero_offset
        +bool is_initialized
        +init(self) esp_err_t
        +get_pulses(self) int32_t
        +reset(self) esp_err_t
    }

    class botao_t {
        +dio_t dio
        +bool active_high
        +bool is_initialized
        +init(self) esp_err_t
        +is_pressed(self) bool
        +attach_isr(self, cb, ctx) esp_err_t
    }

    class led_t {
        +dio_t dio
        +bool state
        +uint32_t last_toggle_ms
        +bool is_initialized
        +init(self) esp_err_t
        +set(self, on) void
        +toggle(self) void
        +update_blink(self, period_ms, now_ms) void
    }

    class display_t {
        +i2c_t i2c
        +bool is_connected
        +uint32_t last_reconnect_ms
        +uint32_t last_update_ms
        +char line1_cache[17]
        +char line2_cache[17]
        +init(self) esp_err_t
        +write_lines(self, l1, l2, now_ms) bool
    }

    class modbus_if_t {
        <<interface>>
        +void *ctx
        +mb_reg_bank_t *regs
        +init(ctx) esp_err_t
        +poll(ctx, timeout_ms) bool
        +pop_command(regs) uint16_t
        +pop_remote_emergency(regs) bool
        +pop_remote_start(regs) bool
        +get_setpoint(regs) float
        +get_pid_gains(regs, kp, ki, kd) void
        +set_telemetry(regs, ...) void
    }

    class modbus_rtu_t {
        +modbus_if_t iface
        +mb_reg_bank_t regs
        +usart_t usart
        +uint8_t slave_id
        +uint8_t rx_buf[256]
        +uint8_t tx_buf[256]
        +size_t rx_len
        +bool is_initialized
    }

    class modbus_tcp_t {
        +modbus_if_t iface
        +mb_reg_bank_t regs
        +esp_netif_t *netif
        +uint8_t slave_id
        +uint16_t tcp_port
        +void *mbc_handle
        +bool is_initialized
    }

    class wiz_eth_t {
        +spi_t spi
        +dio_t rst_dio
        +wiz_eth_config_t config
        +esp_netif_t *netif
        +esp_eth_handle_t eth_handle
        +bool link_up
        +bool is_initialized
        +init(self) esp_err_t
        +get_netif(self) esp_netif_t*
        +is_link_up(self) bool
    }

    class mb_reg_bank_t {
        +mb_holding_regs_t holding
        +mb_input_regs_t input
        +uint8_t discrete_inputs
        +uint8_t coils
    }

    class dio_t
    class pwm_t
    class pcnt_t
    class i2c_t
    class usart_t
    class spi_t

    app_controller_t *-- guia_linear_t : 1
    app_controller_t o-- modbus_if_t : 1 (DI)
    app_controller_t *-- display_t : 1
    app_controller_t *-- led_t : 1
    app_controller_t *-- botao_t : 3 (start, emerg, safety)

    guia_linear_t *-- servo_motor_t : 1
    guia_linear_t *-- botao_t : 1 (sensor_home)

    servo_motor_t *-- motor_t : 1
    servo_motor_t *-- encoder_t : 1

    motor_t *-- pwm_t : 1
    motor_t *-- dio_t : 2 (in1, in2)
    encoder_t *-- pcnt_t : 1
    botao_t *-- dio_t : 1
    led_t *-- dio_t : 1
    display_t *-- i2c_t : 1

    modbus_rtu_t *-- modbus_if_t : implementa
    modbus_rtu_t *-- mb_reg_bank_t : 1
    modbus_rtu_t *-- usart_t : 1

    modbus_tcp_t *-- modbus_if_t : implementa
    modbus_tcp_t *-- mb_reg_bank_t : 1
    modbus_tcp_t o-- wiz_eth_t : usa esp_netif_t*

    wiz_eth_t *-- spi_t : 1
    wiz_eth_t *-- dio_t : 1 (rst_dio)
```

---

## 2. Nível 1 — HAL (`main/hal/`)

### 2.1 `dio_t` (`dio.h` / `dio.c`)
Abstração de pino GPIO digital (entrada/saída, resistor pull, interrupção de borda).
- **Enums:** `dio_dir_t` (`DIO_INPUT`, `DIO_OUTPUT`), `dio_pull_t` (`DIO_PULL_NONE`, `DIO_PULL_UP`, `DIO_PULL_DOWN`), `dio_intr_t` (`DIO_INTR_NONE`, `DIO_INTR_RISING`, `DIO_INTR_FALLING`, `DIO_INTR_ANYEDGE`).
- **Callback:** `typedef void (*dio_isr_cb_t)(void *ctx);`
- **Atributos:** `pin`, `dir`, `pull`, `intr`, `current_output`, `is_initialized`.
- **Estado de módulo:** `static bool s_isr_service_installed` (evita reinstalar `gpio_install_isr_service(ESP_INTR_FLAG_IRAM)`).
- **Construtor:** `dio_create(self, pin, dir, pull, intr)`
- **Métodos:** `init()`, `read()`, `write(level)`, `toggle()`, `attach_isr(cb, ctx)`.

### 2.2 `pwm_t` (`pwm.h` / `pwm.c`)
Gerador PWM usando o periférico **MCPWM** (grupo 0, contagem crescente *UP*, atualização de comparador em *TEZ* — Timer Empty Zero).
- **Constante:** `PWM_RESOLUTION_HZ = 10000000` (10 MHz).
- **Atributos:** `pin`, `freq_hz`, `period_ticks` (`10 MHz / freq_hz`), `current_duty_pct`, `is_initialized`, handles `timer`, `oper`, `cmpr`, `gen`.
- **Construtor:** `pwm_create(self, pin, freq_hz)`
- **Métodos:** `init()`, `set_duty(duty_pct)` (satura `[0.0, 100.0]`, trata `NaN`/`Inf` como `0.0`).

### 2.3 `pcnt_t` (`pcnt.h` / `pcnt.c`)
Contador de pulsos em quadratura **4×** (decodificação de bordas e níveis nos canais A e B) com extensão de 16 bits para 32 bits via *watchpoints* e ISR.
- **Constantes:** `PCNT_WATCHPOINT_MAX = 30000`, `PCNT_WATCHPOINT_MIN = -30000` (limites de hardware `-32768..32767`).
- **Atributos:** `gpio_a`, `gpio_b`, `max_glitch_ns`, `volatile int32_t accumulated_overflows`, `is_initialized`, handles `unit`, `chan_a`, `chan_b`, `portMUX_TYPE spinlock`.
- **ISR:** `pcnt_on_reach_isr` (`IRAM_ATTR`) — incrementa/decrementa `accumulated_overflows` e chama `pcnt_unit_clear_count`.
- **Construtor:** `pcnt_create(self, gpio_a, gpio_b, max_glitch_ns)`
- **Métodos:** `init()` (habilita pull-ups internos nos GPIOs A e B), `get_count()` (`overflow * 30000 + hw_count`), `clear()`.

### 2.4 `i2c_t` (`i2c.h` / `i2c.c`)
Wrapper sobre o driver **I2C Master v2** (`driver/i2c_master.h`) no barramento `I2C_NUM_0`, `glitch_ignore_cnt = 7`, pull-up interno habilitado, `timeout_ms = 50`.
- **Atributos:** `sda_pin`, `scl_pin`, `dev_addr`, `clk_speed_hz`, `timeout_ms`, `is_initialized`, `bus_handle`, `dev_handle`.
- **Construtor:** `i2c_create(self, sda_pin, scl_pin, dev_addr, clk_speed_hz)`
- **Métodos:** `init()` (idempotente), `write_bytes(data, len)`.

### 2.5 `usart_t` (`usart.h` / `usart.c`)
Apesar do nome `usart_t`, implementa comunicação serial sobre o periférico **USB Serial JTAG nativo** do ESP32-S3 (`driver/usb_serial_jtag.h`).
- **Atributos:** `baudrate` (armazenado, mas ignorado pelo driver USB CDC/JTAG nativo), `rx_buf_size = 1024`, `tx_buf_size = 1024`, `is_initialized`.
- **Efeito colateral em `init()`:** Chama `esp_log_level_set("*", ESP_LOG_NONE)` para evitar que logs ASCII corrompam o fluxo binário Modbus RTU.
- **Construtor:** `usart_create(self, baudrate)`
- **Métodos:** `init()`, `read(buf, max_len, timeout_ms)`, `write(buf, len, timeout_ms)`.

### 2.6 `spi_t` (`spi.h` / `spi.c`)
Inicializador de barramento SPI Master com `SPI_DMA_CH_AUTO` (aceita `ESP_ERR_INVALID_STATE` como sucesso se o barramento já estiver inicializado).
- **Atributos:** `host` (`spi_host_device_t`), `sclk_pin`, `mosi_pin`, `miso_pin`, `is_initialized`.
- **Construtor:** `spi_create(self, host, sclk_pin, mosi_pin, miso_pin)`
- **Métodos:** `init()`.

### 2.7 `timer` (`timer.h` / `timer.c`)
Módulo funcional (sem `struct`):
- `uint32_t millis(void)` — `esp_timer_get_time() / 1000ULL` (rollover em ~49,7 dias).
- `uint64_t micros(void)` — `esp_timer_get_time()`.
- `void delay_us(uint32_t us)` — `esp_rom_delay_us(us)` (**busy-wait**, não cede CPU).

---

## 3. Nível 2 — Drivers (`main/drivers/`)

### 3.1 `motor_t` (`motor.h` / `motor.c`)
Driver de ponte H controlada por 1 pino PWM + 2 pinos digitais (`IN1`, `IN2`).
- **Composição:** `pwm_t pwm`, `dio_t in1`, `dio_t in2`.
- **Atributos:** `current_effort` (`[-100, +100]`), `last_direction` (`+1`, `-1`, `0`), `is_initialized`.
- **Métodos:**
  - `init()`: inicializa `IN1=0`, `IN2=0`, depois `pwm`.
  - `set_effort(effort_pct)`: se `NaN`/`Inf`, chama `brake()`. Satura em `[-100, +100]`. Se houver reversão (`last_direction != 0 && target_dir != 0 && last_direction != target_dir`), executa `brake()` e aguarda `delay_us(100)`. Depois aplica `pwm = |effort_pct|` e configura `IN1/IN2`.
  - `brake()`: define `PWM = 0`, `IN1 = 0`, `IN2 = 0`, `last_direction = 0`, `current_effort = 0`.

### 3.2 `encoder_t` (`encoder.h` / `encoder.c`)
- **Composição:** `pcnt_t pcnt`.
- **Atributos:** `direction_sign` (`+1` ou `-1`), `zero_offset`, `is_initialized`.
- **Métodos:** `init()`, `get_pulses()` (`(raw - zero_offset) * direction_sign`), `reset()` (zera `zero_offset` e chama `pcnt.clear`).

### 3.3 `botao_t` (`botao.h` / `botao.c`)
- **Composição:** `dio_t dio` (sempre `DIO_INPUT`).
- **Atributos:** `active_high`, `is_initialized`.
- **Métodos:** `init()`, `is_pressed()` (`active_high ? level : !level`), `attach_isr(cb, ctx)`.

### 3.4 `led_t` (`led.h` / `led.c`)
- **Composição:** `dio_t dio` (`DIO_OUTPUT`, `DIO_PULL_DOWN`).
- **Atributos:** `state`, `last_toggle_ms`, `is_initialized`.
- **Métodos:** `init()`, `set(on)`, `toggle()`, `update_blink(period_ms, now_ms)` (se `period_ms == 0`, mantém ligado; caso contrário, inverte a cada `period_ms`, ou seja, `period_ms` é o **meio período**).

### 3.5 `display_t` (`display.h` / `display.c`)
Driver de display LCD 16×2 compatível com HD44780 via expansor I2C **PCF8574** em modo 4 bits (`RS=bit0`, `RW=0`, `EN=bit2`, `BL=bit3` sempre ligado).
- **Composição:** `i2c_t i2c`.
- **Atributos:** `is_connected`, `last_reconnect_ms`, `last_update_ms`, `line1_cache[17]`, `line2_cache[17]`.
- **Métodos:** `init()` (inicializa I2C e executa `lcd_hw_handshake`), `write_lines(line1, line2, now_ms)` (tenta reconectar a cada `2000 ms` se desconectado; escreve 16 caracteres na linha `0x80` e 16 na linha `0xC0`; em qualquer erro I2C, marca `is_connected = false`).

### 3.6 `wiz_eth_t` (`wiz_eth.h` / `wiz_eth.c`)
Driver Ethernet para o módulo **WIZ550io (W5500)** sobre SPI2 usando `espressif/w5500`, `esp_eth` e `esp_netif`.
- **Composição:** `spi_t spi`, `dio_t rst_dio`.
- **Atributos:** `wiz_eth_config_t config`, `esp_netif_t *netif`, `esp_eth_handle_t eth_handle`, `link_up`, `is_initialized`.
- **Métodos:** `init()` (reset físico `50 ms LOW -> 500 ms HIGH`, inicia SPI, serviço ISR, netif, event loop, configura W5500 modo 0 com MAC fixo `02:00:00:12:34:56`, para DHCP cliente, aplica IP/máscara/gateway estáticos, registra handler de eventos `ETH_EVENT`/`IP_EVENT_ETH_GOT_IP`, inicia interface), `get_netif()`, `is_link_up()`.

### 3.7 Subsistema Modbus (`modbus_if.h`, `modbus_regs.{h,c}`, `modbus_rtu.{h,c}`, `modbus_tcp.{h,c}`)
- **`mb_reg_bank_t`:** Contém `mb_holding_regs_t holding` (9 regs), `mb_input_regs_t input` (7 regs), `uint8_t discrete_inputs` (4 bits), `uint8_t coils` (3 bits). Funções auxiliares: `mb_float_to_regs`, `mb_regs_to_float`, `mb_reg_bank_init`, `pop_command`, `pop_remote_emergency`, `pop_remote_start`, `get_setpoint`, `get_pid_gains`, `set_telemetry`.
- **`modbus_if_t`:** Interface de DI vinculada via `modbus_if_bind_bank(...)`.
- **`modbus_rtu_t`:** Implementação própria de escravo RTU com CRC-16/MODBUS (polinômio `0xA001`), buffers `rx_buf[256]` e `tx_buf[256]`, suportando FCs `0x01`, `0x02`, `0x03`, `0x04`, `0x05`, `0x06` e `0x10`.
- **`modbus_tcp_t`:** Wrapper sobre `mbc_slave_create_tcp` (`espressif/esp-modbus`), mapeando diretamente os 4 campos de `self->regs` via `mbc_slave_set_descriptor`. Seu `poll(timeout_ms)` apenas executa `vTaskDelay(pdMS_TO_TICKS(timeout_ms))`, pois o servidor `esp-modbus` roda de forma assíncrona.

---

## 4. Biblioteca de Blocos de Controle (`main/blocos/control_blocks.{h,c}`)

Sem ponteiros de função; funções stateless e stateful com estruturas mínimas:
- `blk_integrator_t { float accumulator; }`
- `blk_derivative_t { float prev_input; bool is_initialized; }`
- `blk_ema_t { float prev_output; bool is_initialized; }`
- **Algébricas:** `blk_sum`, `blk_sum3`, `blk_gain`, `blk_clamp`, `blk_deadband`, `blk_saturation`.
- **Com estado:** `blk_integrator_reset`, `blk_integrator_aw`, `blk_derivative_reset`, `blk_derivative`, `blk_ema_reset`, `blk_lowpass_ema`.

*(As equações matemáticas exatas estão documentadas em [05-controle-cinematica-e-fsm.md](05-controle-cinematica-e-fsm.md).)*

---

## 5. Nível 3 — Máquina (`main/maquina/`)

### 5.1 `servo_motor_t` (`servo_motor.h` / `servo_motor.c`)
Agrupa o atuador e o sensor de rotação em uma única abstração de servo.
- **Composição:** `motor_t motor`, `encoder_t encoder`.
- **Métodos:** `init()`, `set_effort(effort_pct)`, `brake()`, `get_pulses()`, `zero_encoder()`, `get_effort()`.

### 5.2 `guia_linear_t` (`guia_linear.h` / `guia_linear.c`)
Núcleo de domínio do eixo linear e fronteira de sincronização (*thread-safe boundary*) entre Core 0 e Core 1.
- **Enum:** `guia_mode_t` (`GUIA_MODE_IDLE = 0`, `GUIA_MODE_CLOSED_LOOP = 1`, `GUIA_MODE_EMERGENCY = 2`, `GUIA_MODE_HOMING = 3`).
- **DTO de telemetria:** `guia_telemetry_t` (`position_mm`, `velocity_mm_s`, `effort_pct`, `active_mode`, `is_home_pressed`, `routine_finished`).
- **Composição:** `servo_motor_t servo`, `botao_t sensor_home` (NF ligado ao GND, `active_high = true`, `DIO_PULL_UP`), 5 blocos de estado (`st_vel_deriv`, `st_vel_ema`, `st_pid_int`, `st_pid_d_deriv`, `st_pid_d_ema`), `portMUX_TYPE lock`.
- **Métodos:** `init()`, `step(dt)` (chamado no Core 1), `set_setpoint()`, `set_pid_gains()`, `start_closed_loop()`, `start_homing()`, `stop_idle()`, `emergency_stop()`, `get_telemetry()` (chamados no Core 0).

---

## 6. Nível 4 — Aplicação (`main/app/`)

### 6.1 `app_controller_t` (`app_controller.h` / `app_controller.c`)
Orquestrador raiz do sistema.
- **Enum:** `app_state_t` (`APP_STATE_IDLE = 0`, `APP_STATE_MOVING = 1`, `APP_STATE_EMERGENCY = 2`, `APP_STATE_HOMING = 3`).
- **Composição:** `guia_linear_t guia`, `display_t display`, `led_t led`, `botao_t btn_start`, `botao_t btn_emergency`, `botao_t btn_safety_enable`.
- **Agregação (DI):** `modbus_if_t *modbus`.
- **Estado atômico:** `_Atomic uint16_t state`.
- **Handles FreeRTOS:** `control_task_handle`, `supervision_task_handle`.
- **Construtor:** `app_controller_create(self, modbus)`
- **Métodos:**
  - `init()`: inicializa todos os subsistemas, anexa `app_emergency_isr` no GPIO 12 e instala `gpio_pin_glitch_filter` no GPIO 12.
  - `start()`: cria `GuiaControl1kHz` (Core 1, prio 10, stack 4096) e `AppSupervision` (Core 0, prio 5, stack 4096).
  - `request_state(new_state)`: aplica as regras de transição e *latch* de emergência.
  - `trigger_emergency()`: força `APP_STATE_EMERGENCY`, chama `guia.emergency_stop` e notifica `control_task_handle`.

---

## 7. Diagrama UML — Supervisório SCADA (Python / PyQt6)

```mermaid
classDiagram
    direction TB

    class QMainWindow
    class QThread
    class QLabel
    class QFrame

    class SupervisoryMainWindow {
        +str current_theme
        +int max_points
        +deque time_history
        +deque setpoint_history
        +deque position_history
        +deque velocity_history
        +deque duty_history
        +ModbusWorker modbus_worker
        +StatusBadge conn_badge
        +StatusBadge state_badge
        +DigitalDisplayCard card_pos, card_sp, card_err, card_vel, card_duty
        +init_ui()
        +toggle_theme()
        +toggle_connection()
        +on_telemetry_updated(data)
        +on_connection_status_changed(connected, msg)
        +send_command(cmd_code)
        +send_emergency_stop()
        +apply_pid_gains()
    }

    class ModbusWorker {
        +str host
        +int port
        +int slave_id
        +float poll_interval_sec
        +float reconnect_interval_sec
        +pyqtSignal telemetry_updated
        +pyqtSignal connection_status_changed
        +pyqtSignal log_message
        -ModbusTcpClient _client
        -Queue _command_queue
        -int _poll_cycle
        -dict _cached_slow_telemetry
        +set_connection_params(host, port, slave_id)
        +connect_modbus()
        +disconnect_modbus()
        +queue_setpoint(val)
        +queue_command(code)
        +queue_emergency()
        +queue_pid_gains(kp, ki, kd)
        +run()
        +stop_thread()
    }

    class StatusBadge {
        +dict STATE_MAP_DARK
        +dict STATE_MAP_LIGHT
        +str current_theme
        +set_theme(theme)
        +set_colors(fg, bg)
        +update_machine_state(state_code)
    }

    class DigitalDisplayCard {
        +str title_text
        +str unit_text
        +str accent_color
        +str current_theme
        +set_theme(theme)
        +set_value(val_text, custom_color)
        +get_value() str
        +get_unit() str
    }

    SupervisoryMainWindow --|> QMainWindow
    ModbusWorker --|> QThread
    StatusBadge --|> QLabel
    DigitalDisplayCard --|> QFrame

    SupervisoryMainWindow *-- ModbusWorker : 1
    SupervisoryMainWindow *-- StatusBadge : 2
    SupervisoryMainWindow *-- DigitalDisplayCard : 5
```
