# 06 — Hardware, Pinout (ESP32-S3) e Protocolos de Comunicação

## 1. Mapeamento Completo de Pinos (ESP32-S3)

Todos os pinos são definidos em `main/app/app_controller.h` (lógica `3,3 V`):

| Macro | GPIO | Direção | Pull Interno | Lógica Ativa / Interrupção | Periférico | Função |
| :--- | :-: | :-: | :-: | :--- | :--- | :--- |
| `APP_PIN_I2C_SDA` | **1** | I/O | Pull-up | — | `I2C_NUM_0` | Dados SDA do LCD 16×2 (`0x27`, `50 kHz`) |
| `APP_PIN_I2C_SCL` | **2** | Out | Pull-up | — | `I2C_NUM_0` | Clock SCL do LCD 16×2 |
| `APP_PIN_MOTOR_PWM` | **4** | Out | — | Ativo alto | `MCPWM0` | PWM de velocidade da ponte H (`20 kHz`) |
| `APP_PIN_MOTOR_IN1` | **5** | Out | None | Ativo alto | GPIO | Direção 1 da ponte H |
| `APP_PIN_MOTOR_IN2` | **6** | Out | None | Ativo alto | GPIO | Direção 2 da ponte H |
| `APP_PIN_LED_STATUS` | **7** | Out | Pull-down | Ativo alto | GPIO | LED indicador de status da FSM |
| `APP_PIN_ETH_MOSI` | **8** | Out | — | — | `SPI2_HOST` | MOSI do WIZ550io (W5500) |
| `APP_PIN_ETH_RST` | **9** | Out | None | Ativo baixo (reset) | GPIO | Reset por hardware do WIZ550io |
| `APP_PIN_ETH_MISO` | **10** | In | — | — | `SPI2_HOST` | MISO do WIZ550io (W5500) |
| `APP_PIN_BTN_START` | **11** | In | Pull-down | Ativo alto, sem ISR | GPIO | Botão físico Start/Stop (debounce 50 ms) |
| `APP_PIN_BTN_EMERGENCY` | **12** | In | Pull-down | Ativo alto, ISR `POSEDGE` + glitch filter | GPIO | Botão físico E-Stop (debounce 10 ms no Core 1) |
| `APP_PIN_SAFETY_ENABLE` | **13** | In | Pull-down | Ativo alto, sem ISR | GPIO | Sinal Safety Enable *(monitorado via Modbus)* |
| `APP_PIN_ENCODER_A` | **14** | In | Pull-up | Quadratura 4×, filtro `1000 ns` | `PCNT` | Canal A do encoder incremental |
| `APP_PIN_ENCODER_B` | **15** | In | Pull-up | Quadratura 4×, filtro `1000 ns` | `PCNT` | Canal B do encoder incremental |
| `APP_PIN_ETH_INT` | **17** | In | — | Interrupção W5500 | GPIO | Interrupção do WIZ550io (W5500) |
| `APP_PIN_ETH_SCLK` | **18** | Out | — | — | `SPI2_HOST` | Clock SPI do WIZ550io (`5 MHz`, modo 0) |
| `APP_PIN_ETH_CS` | **21** | Out | — | Ativo baixo | `SPI2_HOST` | Chip Select do WIZ550io |
| `APP_PIN_HOME_SENSOR` | **37** | In | Pull-up | **Ativo alto** (NF ao GND) | GPIO | Sensor de fim de curso *home* |
| *(USB nativo)* | **19/20** | I/O | — | — | `USB_SERIAL_JTAG` | Modbus RTU (modo RTU) e gravação/console secundário |

> **Nota sobre o sensor *home* (GPIO 37):** O contato é **Normalmente Fechado (NF)** ligado ao GND com pull-up interno habilitado. Em repouso (fora do *home*), o pino lê `LOW` (`false`). Quando acionado (ou se o cabo romper), o contato abre e o pull-up leva o pino a `HIGH` (`true`).

### 1.1 Esquemáticos Elétricos de Segurança e Referência

**Botão de Emergência — E-Stop (GPIO 12, NA / Ativo-ALTO com Pull-Down interno):**
```text
                  +3.3V
                    │
             ┌──────┴──────┐
             │ Botão NA    │  (Normalmente Aberto / Active-HIGH)
             │  (E-Stop)   │
             └──────┬──────┘
                    │
   ESP32-S3 GPIO 12 ◄───────┐
   (ISR borda subida +      │
    glitch filter HW) ┌─────┴─────┐
                      │ Pull-Down │
                      │  Interno  │
                      └─────┬─────┘
                           GND
```

**Sensor *Home* (GPIO 37, NF ao GND com Pull-Up interno ~45 kΩ — *fail-safe* para fio partido):**
```text
       +3.3V (Pull-Up interno ~45 kΩ)
             │
             ├──────────────────────────► ESP32-S3 GPIO 37 (Entrada Digital)
             │
        ┌────┴────┐
        │ SENSOR  │ (NF / NC — Fechado para GND quando fora do Home)
        └────┬────┘
             │
            GND
```

---

## 2. Detalhes dos Periféricos

### 2.1 MCPWM (`main/hal/pwm.c`)
- **Grupo:** `0`, modo de contagem crescente (`MCPWM_TIMER_COUNT_MODE_UP`).
- **Resolução do timer:** `10 MHz` (`PWM_RESOLUTION_HZ = 10000000`).
- **Frequência:** `20 kHz` (`APP_MOTOR_PWM_FREQ_HZ = 20000`) → `period_ticks = 500` (resolução efetiva de **0,2%** por tick).
- **Atualização:** `update_cmp_on_tez = true` (sem glitches no meio do ciclo).
- **Ações do gerador:** `EMPTY → HIGH`, `COMPARE → LOW`.

### 2.2 PCNT — Quadratura 4× (`main/hal/pcnt.c`)
- **Limites de hardware:** `-32768` a `+32767` (16 bits).
- **Filtro de glitch:** `1000 ns` (`APP_ENCODER_GLITCH_NS`).
- **Decodificação 4×:**
  - Canal A (borda em `GPIO 14`, nível em `GPIO 15`): subida incrementa, descida decrementa; nível baixo mantém, nível alto inverte.
  - Canal B (borda em `GPIO 15`, nível em `GPIO 14`): subida incrementa, descida decrementa; nível baixo inverte, nível alto mantém.
- **Extensão de faixa:** *Watchpoints* em `+30000` e `-30000` disparam `pcnt_on_reach_isr`, acumulando em `int32_t accumulated_overflows`.

### 2.3 LCD 16×2 I2C (`main/drivers/display.c`)
- **Barramento:** `I2C_NUM_0`, endereço 7 bits `0x27`, `50 kHz`, timeout `50 ms`, `glitch_ignore_cnt = 7`.
- **Expansor PCF8574 (modo 4 bits):** `D7..D4` nos bits 7..4, `BL = bit 3` (sempre `1`), `EN = bit 2`, `RW = bit 1` (`0`), `RS = bit 0`.
- **Handshake de inicialização:** `15 ms` → `0x30` → `4.5 ms` → `0x30` → `150 µs` → `0x30` → `150 µs` → `0x20` → `0x28` (2 linhas, 5×8) → `0x0C` (ON, cursor OFF) → `0x01` (Clear) → `0x06` (Entry mode).
- **Formato exibido (`app_format_lcd_lines`):**
  ```text
  P: 123.45 mm
  V: 45.2 S:MOVING
  ```
- **Reconexão automática:** Se qualquer escrita falhar, `is_connected = false`; a cada `2000 ms` tenta novo `lcd_hw_handshake`.

### 2.4 Ethernet WIZ550io / W5500 (`main/drivers/wiz_eth.c`)
- **Sequência de reset:** `GPIO 9` em `LOW` por `50 ms`, depois `HIGH` por `500 ms`.
- **SPI2:** `5 MHz`, modo 0, `queue_size = 20`, DMA automático (`SPI_DMA_CH_AUTO`).
- **Endereço MAC fixo:** `02:00:00:12:34:56` (unicast administrado localmente).
- **IPv4 estático (DHCP desabilitado):**
  - IP: `CONFIG_WIZ_ETH_STATIC_IP` (padrão `192.168.1.100`)
  - Máscara: `CONFIG_WIZ_ETH_STATIC_NETMASK` (padrão `255.255.255.0`)
  - Gateway: `CONFIG_WIZ_ETH_STATIC_GW` (padrão `192.168.1.1`)
  - Porta Modbus TCP: `CONFIG_MODBUS_TCP_PORT` (padrão `502`)

---

## 3. Protocolo Modbus (RTU e TCP)

### 3.1 Codificação de Dados
- **Slave ID / Unit ID:** `1` (`MB_DEFAULT_SLAVE_ADDR`).
- **Inteiros 16 bits:** Big-Endian.
- **Float32 (IEEE 754):** Ocupa 2 registradores consecutivos de 16 bits em ordem **Big-Endian de palavras (ABCD / MSW primeiro)**:
  - Endereço `N`: `hi` = `(bits >> 16) & 0xFFFF` (MSW)
  - Endereço `N+1`: `lo` = `bits & 0xFFFF` (LSW)
  - No Python: `struct.pack(">f", val)` → `struct.unpack(">HH", raw)`.

### 3.2 Mapa de Registradores (`main/drivers/modbus_regs.h`)

#### Holding Registers — Leitura/Escrita (`FC 0x03`, `0x06`, `0x10`) — Total: 9

| Endereço (Hex) | Dec | Nome | Tipo | Unidade / Faixa | Padrão | Descrição |
| :---: | :-: | :--- | :--- | :--- | :---: | :--- |
| `0x0000`–`0x0001` | 0–1 | `setpoint` | Float32 | `mm` (`0.0`–`670.0`) | `0.0` | Posição alvo da guia linear (`NaN`/`Inf` → `0.0`). |
| `0x0002` | 2 | `command` | uint16 | Ver tabela abaixo | `0` | Comando de operação (**auto-clear** para `0` após consumo). |
| `0x0003`–`0x0004` | 3–4 | `kp` | Float32 | `>= 0.0` | `2.0` | Ganho proporcional PID. |
| `0x0005`–`0x0006` | 5–6 | `ki` | Float32 | `>= 0.0` | `0.5` | Ganho integral PID. |
| `0x0007`–`0x0008` | 7–8 | `kd` | Float32 | `>= 0.0` | `0.05` | Ganho derivativo PID. |

> **Códigos do registrador `command` (`0x0002`):**
> - `0` (`MB_CMD_NONE`): Nenhum comando.
> - `1` (`MB_CMD_START`): Solicita `APP_STATE_MOVING`.
> - `2` (`MB_CMD_STOP`): Solicita `APP_STATE_IDLE` (também limpa `EMERGENCY` se E-Stop físico estiver solto).
> - `3` (`MB_CMD_RESET`): Solicita `APP_STATE_IDLE` (mesmo efeito de `STOP`).
> - `4` (`MB_CMD_HOME`): Solicita `APP_STATE_HOMING`.
> - `99` (`MB_CMD_SIMULATE_EMERGENCY`): Dispara `trigger_emergency()`.

#### Input Registers — Somente Leitura (`FC 0x04`) — Total: 7

| Endereço (Hex) | Dec | Nome | Tipo | Unidade | Descrição |
| :---: | :-: | :--- | :--- | :--- | :--- |
| `0x0000`–`0x0001` | 0–1 | `pos` | Float32 | `mm` | Posição atual estimada pelo encoder. |
| `0x0002`–`0x0003` | 2–3 | `vel` | Float32 | `mm/s` | Velocidade atual filtrada (EMA). |
| `0x0004`–`0x0005` | 4–5 | `duty` | Float32 | `%` | Esforço atual aplicado ao motor (`-100.0` a `+100.0`). |
| `0x0006` | 6 | `state` | uint16 | enum | Estado da FSM: `0=IDLE`, `1=MOVING`, `2=EMERGENCY`, `3=HOMING`. |

#### Discrete Inputs — Somente Leitura (`FC 0x02`) — Total: 4

| Bit / Endereço | Sinal | GPIO | `1` significa |
| :-: | :--- | :-: | :--- |
| `0` | Botão E-Stop | 12 | Pressionado / ativo |
| `1` | Botão Start | 11 | Pressionado |
| `2` | Safety Enable | 13 | Ativo (nível alto) |
| `3` | Sensor Home | 37 | Detectado (contato NF aberto) |

#### Coils — Leitura/Escrita (`FC 0x01`, `0x05`) — Total: 3

| Bit / Endereço | Nome | Comportamento |
| :-: | :--- | :--- |
| `0` | `led_status` | Espelho de saída do LED de status (sobrescrito continuamente por `set_telemetry`). |
| `1` | `remote_emergency` | Escrita `1` dispara `trigger_emergency()`; **auto-clear** para `0` após leitura. |
| `2` | `remote_start` | Escrita `1` solicita `APP_STATE_MOVING`; **auto-clear** para `0` após leitura. |

### 3.3 Diferenças entre os Dois Transportes

| Aspecto | Modbus RTU (`modbus_rtu.c`) | Modbus TCP (`modbus_tcp.c`) |
| :--- | :--- | :--- |
| **Camada física** | USB Serial JTAG nativo (`/dev/ttyACM0`, `115200 8N1` nominal) | Ethernet 10/100 via WIZ550io (W5500, SPI2) |
| **Pilha de protocolo** | Implementação própria em C | `espressif/esp-modbus 2.1.3` sobre LwIP |
| **Integridade** | CRC-16/MODBUS (`0xA001`, init `0xFFFF`, LSB primeiro) | TCP checksum + cabeçalho MBAP |
| **Funções suportadas** | `0x01`, `0x02`, `0x03`, `0x04`, `0x05`, `0x06`, `0x10` | Padrão completo do `esp-modbus` slave |
| **Exceções** | `0x02` (Illegal Data Address) | Padrão `esp-modbus` |
| **Execução** | Síncrona dentro de `AppSupervision` (`poll` 2 ms) | Assíncrona em task dedicada `mb_tcp_port` (Core 0, prio 10, até 5 conexões) |
| **Logs ESP-IDF** | **Desabilitados** (`esp_log_level_set("*", ESP_LOG_NONE)`) | Habilitados (UART0 / USB JTAG) |

### 3.4 Fluxo de Dados de Comunicação (Host ↔ ESP32-S3)

```text
 [ SCADA / Host ]      [ Core 0: AppSupervision / modbus_if ]    [ Core 1: guia_linear_t ]
        │                                 │                                  │
        │── FC 0x10 Write Setpoint ──────▶│ (TCP :502 ou USB RTU)            │
        │                                 │── Atualiza Holding 0x0000..0001  │
        │◄─ FC 0x10 ACK ──────────────────│                                  │
        │                                 │── guia.set_setpoint(&guia, sp) ─▶│ (portMUX lock)
        │                                 │                                  │── step(&guia, 0.001f)
        │                                 │                                  │   PID → ServoMotor
        │                                 │◄─ tel = guia.get_telemetry() ────│ (portMUX lock)
        │── FC 0x04 Read Telemetry ──────▶│                                  │
        │◄─ Input Regs 0x0000..0x0006 ────│                                  │
```
