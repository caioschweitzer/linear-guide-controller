# 04 — RTOS, Núcleos (ESP32-S3) e Concorrência

## 1. Arquitetura Dual-Core do ESP32-S3

O ESP32-S3 possui dois núcleos Xtensa LX7 (SMP — *Symmetric Multiprocessing* no FreeRTOS do ESP-IDF). Na configuração atual (`sdkconfig`):
- **`CONFIG_FREERTOS_NUMBER_OF_CORES = 2`**
- **`CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ = 160`** (hardware suporta até 240 MHz)
- **`CONFIG_FREERTOS_HZ = 1000`** (1 tick = `1 ms`)

A estratégia de particionamento é **assimétrica por criticidade temporal**:
- **Core 1 (APP_CPU):** Reservado para a malha determinística de controle em tempo real (`GuiaControl1kHz`, `1000 Hz`).
- **Core 0 (PRO_CPU):** Executa inicialização (`app_main`), supervisão (`AppSupervision`), IHM (LCD I2C, botões, LED), Modbus (`esp-modbus` ou polling RTU), temporizadores do sistema e eventos ESP-IDF.

---

## 2. Mapa Completo de Tasks FreeRTOS

### 2.1 Tasks da Aplicação (`main/app/app_controller.c`)

| Nome da Task | Função | Núcleo | Prioridade | Stack (bytes) | Período / Cadência | Responsabilidades |
| :--- | :--- | :-: | :-: | :-: | :--- | :--- |
| **`GuiaControl1kHz`** | `app_control_task_core1` | **Core 1** | **10** | 4096 | `1 ms` (`1000 Hz`, `vTaskDelayUntil`) | Debounce de 10 ms do E-Stop físico; leitura de encoder; cinemática; PID / homing / freio (`guia.step(0.001f)`). |
| **`AppSupervision`** | `app_supervision_task_core0` | **Core 0** | **5** | 4096 | `~2 ms` (cadenciado por `modbus->poll(..., 2)`) | Poll Modbus; debounce 50 ms do botão Start; despacho de comandos/coils; envio de setpoint/PID; sincronismo de fim de homing; pisca LED; publicação de telemetria; refresh LCD 16×2 a `500 ms` (`2 Hz`). |

### 2.2 Tasks do Sistema / Componentes (`sdkconfig` e padrões ESP-IDF)

| Task / Subsistema | Núcleo (Afinidade) | Prioridade | Stack (bytes) | Ativo Quando | Observações |
| :--- | :-: | :-: | :-: | :--- | :--- |
| `main` (`app_main`) | **Core 0** (`0x0`) | 1 (padrão IDF) | 3584 | Boot | Executa `app_main()`, cria as tasks da aplicação e encerra (`vTaskDelete(NULL)`). |
| `esp_timer` | **Core 0** (`0x0`) | 22 (padrão IDF) | 3584 | Sempre | Callbacks de timer de alta resolução (`esp_timer`). |
| `sys_evt` (event loop) | **Core 0** | 20 (padrão IDF) | 2304 | Modo TCP | Entrega `ETH_EVENT` e `IP_EVENT_ETH_GOT_IP` para `wiz_eth_event_handler`. |
| `tiT` (LwIP TCP/IP) | **Sem afinidade** (`0x7FFFFFFF`) | **18** | 3072 | Modo TCP | **Atenção:** Prioridade 18 > 10 e sem afinidade fixa; pode preemptar `GuiaControl1kHz` no Core 1 (ver [Doc 08](08-operacao-build-e-auditoria-tecnica.md)). |
| `mb_tcp_port` (`esp-modbus`) | **Core 0** (`0x0`) | **10** | 4096 | Modo TCP | Servidor Modbus TCP assíncrono (`CONFIG_FMB_PORT_TASK_*`, até 5 conexões). |
| `modbus_controller` | **Core 0** | Padrão IDF | 4096 | Modo TCP | Controlador de eventos do `esp-modbus`. |
| `eth_w5500` (RX/poll) | **Core 0** (padrão) | 15 (padrão `ETH_MAC_DEFAULT_CONFIG`) | Padrão IDF | Modo TCP | Recepção de frames Ethernet do W5500 via SPI2 (disparada por `INT` GPIO 17). |
| `IDLE0` / `IDLE1` | Core 0 / Core 1 | 0 | Padrão IDF | Sempre | Monitoradas pelo Task Watchdog Timer (`TWDT`). |

---

## 3. Rotinas de Interrupção (ISRs)

| ISR | Arquivo | Fonte / Pino | ATRIBUTO | Ação Executada |
| :--- | :--- | :--- | :--- | :--- |
| **`app_emergency_isr`** | `main/app/app_controller.c` | GPIO 12 (`APP_PIN_BTN_EMERGENCY`, borda de subida) | `IRAM_ATTR` | Lê `gpio_get_level(12)` para rejeitar glitch instantâneo; se ainda `1`, chama `vTaskNotifyGiveFromISR` em `control_task_handle` e `portYIELD_FROM_ISR`. **Não** desliga o motor diretamente (o debounce de 10 ms ocorre no Core 1). |
| **`pcnt_on_reach_isr`** | `main/hal/pcnt.c` | PCNT Unit 0 (`±30000` pulsos) | `IRAM_ATTR` | Adquire `portENTER_CRITICAL_ISR(&self->spinlock)`, incrementa (`+30000`) ou decrementa (`-30000`) `accumulated_overflows`, chama `pcnt_unit_clear_count(unit)` e libera o spinlock. |

---

## 4. Primitivas de Sincronização e Fronteiras de Dados

| Mecanismo | Local | Dados Protegidos | Produtor -> Consumidor |
| :--- | :--- | :--- | :--- |
| **`_Atomic uint16_t state`** | `app_controller_t` | Estado global da FSM (`app_state_t`) | Core 0 (`request_state`, fim de homing) e Core 1 (emergência 10 ms). |
| **`portMUX_TYPE lock`** | `guia_linear_t` | `mode`, `setpoint_mm`, `kp`, `ki`, `kd`, `routine_finished` (e leitura de telemetria em `get_telemetry`) | Core 0 <-> Core 1. Seções críticas curtas (apenas cópia de escalares). |
| **`portMUX_TYPE spinlock`** | `pcnt_t` | `accumulated_overflows` e `clear()` | `pcnt_on_reach_isr` <-> Core 1 (`get_count`) / Core 1 (`clear` no homing). |
| **`vTaskNotifyGiveFromISR`** | `app_controller_t` | Sinalização de borda do E-Stop para `GuiaControl1kHz` | `app_emergency_isr` / `trigger_emergency` -> Core 1. |
| **`vTaskDelayUntil`** | `app_control_task_core1` | Temporização periódica absoluta de `1 ms` | Auto-cadenciamento do Core 1. |

> **Nota sobre `vTaskNotifyGiveFromISR`:** Em `app_control_task_core1`, a notificação é apenas drenada com `(void)ulTaskNotifyTake(pdTRUE, 0)` no início do loop, enquanto o bloqueio ocorre em `vTaskDelayUntil(&last_wake, 1)`. Portanto, a ISR **não acorda** `vTaskDelayUntil` antecipadamente — ela apenas marca uma notificação pendente consumida no próximo tick de `1 ms`.

---

## 5. Diagramas de Sequência

### 5.1 Sequência de Boot (`app_main`)

```mermaid
sequenceDiagram
    participant M as app_main (Core 0)
    participant ETH as wiz_eth_t
    participant MB as modbus_tcp_t / rtu_t
    participant APP as app_controller_t
    participant RTOS as FreeRTOS

    M->>ETH: wiz_eth_create() + init() (se WIZ_TCP)
    Note right of ETH: Reset 50ms LOW + 500ms settle<br/>SPI2 + W5500 + IP estático
    M->>MB: modbus_tcp_create() ou modbus_rtu_create()
    M->>APP: app_controller_create(&g_app, &iface)
    Note right of APP: Constrói guia, servo, motor, encoder,<br/>botões, led, display (sem tocar HW)
    M->>APP: g_app.init(&g_app)
    Note right of APP: Inicializa GPIOs, LED, LCD I2C,<br/>guia (MCPWM, PCNT), Modbus,<br/>anexa ISR + glitch filter no GPIO 12
    M->>APP: g_app.start(&g_app)
    APP->>RTOS: xTaskCreatePinnedToCore("GuiaControl1kHz", prio 10, Core 1)
    APP->>RTOS: xTaskCreatePinnedToCore("AppSupervision", prio 5, Core 0)
    M-->>RTOS: app_main retorna (task main encerrada)
```

### 5.2 Ciclo de Controle 1 kHz (Core 1) vs Supervisão (Core 0)

```mermaid
sequenceDiagram
    participant C1 as GuiaControl1kHz (Core 1)
    participant GL as guia_linear_t (lock)
    participant C0 as AppSupervision (Core 0)
    participant MB as modbus_if_t

    loop A cada 1 ms (vTaskDelayUntil)
        C1->>C1: Checa btn_emergency (debounce 10 ticks)
        C1->>GL: step(0.001f)
        activate GL
        GL->>GL: portENTER_CRITICAL (copia mode, sp, kp, ki, kd)
        GL->>GL: Lê PCNT -> pos_mm -> vel_mm_s (EMA)
        GL->>GL: Executa modo (PID / Homing / Brake / Idle)
        GL->>GL: Aplica esforço no servo_motor_t
        deactivate GL
    end

    loop A cada ~2 ms
        C0->>MB: poll(ctx, 2)
        C0->>C0: Debounce botão Start (50 ms)
        C0->>MB: pop_command / pop_remote_emergency / pop_remote_start
        C0->>MB: get_setpoint / get_pid_gains
        C0->>GL: set_setpoint / set_pid_gains (com lock)
        C0->>GL: get_telemetry() (com lock)
        C0->>C0: Atualiza LED e (a cada 500 ms) LCD I2C
        C0->>MB: set_telemetry(...)
    end
```

### 5.3 Fluxo de Emergência (Hardware)

```mermaid
sequenceDiagram
    participant PIN as GPIO 12 (E-Stop)
    participant FLT as Pin Glitch Filter
    participant ISR as app_emergency_isr
    participant C1 as GuiaControl1kHz (Core 1)
    participant GL as guia_linear_t

    PIN->>FLT: Borda de subida (HIGH)
    FLT->>ISR: Pulso válido
    ISR->>ISR: gpio_get_level(12) == 1?
    ISR->>C1: vTaskNotifyGiveFromISR()
    Note over C1: Conta 10 ticks consecutivos (10 ms)<br/>com btn_emergency.is_pressed() == true
    C1->>C1: atomic_store(&state, APP_STATE_EMERGENCY)
    C1->>GL: emergency_stop() (mode = EMERGENCY)
    C1->>GL: step() -> reset PID + servo.brake()
```

---

## 6. Watchdogs e Supervisão de Saúde

Configurados em `sdkconfig`:
- **Task Watchdog Timer (`TWDT`):** Habilitado (`CONFIG_ESP_TASK_WDT_EN=y`), timeout de **5 segundos**, monitorando **`IDLE0` e `IDLE1`** (`CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0/1=y`).
  - No Core 1, `GuiaControl1kHz` cede o núcleo a `IDLE1` ao chamar `vTaskDelayUntil` (desde que o ciclo leve `< 1 ms`).
  - No Core 0, `AppSupervision` cede o núcleo a `IDLE0` dentro de `modbus->poll(..., 2)` (em TCP via `vTaskDelay(2)`; em RTU via `usb_serial_jtag_read_bytes(..., 2)`).
- **Interrupt Watchdog Timer (`IWDT`):** Habilitado (`CONFIG_ESP_INT_WDT=y`), timeout de **300 ms**, monitorando ambos os núcleos (`CONFIG_ESP_INT_WDT_CHECK_CPU1=y`). Impede travamentos em ISRs ou seções críticas (`portENTER_CRITICAL`) longas.
