# Design

## Context

O firmware atual do controlador da guia linear no ESP32-S3 possui forte acoplamento entre periféricos, protocolo Modbus, máquina de estados e leis de controle em `main/src/main.c` e `main/src/modbus_slave.c`, além de código condicional `#ifdef HOST_TEST` espalhado em todos os arquivos. Veja `proposal.md` para a motivação completa.

## Goals / Non-Goals

**Goals:**
- Estruturar todo o firmware em **4 níveis estritos de abstração** (`HAL` -> `Driver` -> `Máquina` -> `Aplicação`) mais um módulo de **Funções de Bloco** (`blocos/`).
- Implementar orientação a objetos em C utilizando **Padrão A** (ponteiros para funções diretamente nas structs de cada objeto).
- Remover 100% das diretivas `#ifdef HOST_TEST` e mocks de PC do código do firmware.
- Isolar o FreeRTOS na fronteira entre a `Aplicação` e a `GuiaLinear`.
- Manter compatibilidade binária total com o mapa de registradores Modbus RTU via USB e o pinout físico do ESP32-S3.

**Non-Goals:**
- Alterar o supervisório Python (`tools/supervisory/`).
- Manter compatibilidade com compilação de código C do firmware no host Linux (`HOST_TEST`).

## Decisions

### 1. Padrão de Orientação a Objetos em C: Ponteiros Direto na Struct (Padrão A)
- **Escolha**: Cada objeto das camadas `HAL`, `Driver`, `Máquina` e `Aplicação` é uma `struct` que armazena seus atributos/estado e ponteiros diretos para seus métodos (recebendo `Self *self` como primeiro parâmetro), inicializados por uma função construtora (`<modulo>_create` / `<modulo>_bind`).
- **Alternativa considerada**: VTable (`const Ops *vptr`) separada da struct. Descartada a pedido do usuário em favor da legibilidade direta (`motor.set_effort(&motor, duty)`).

### 2. Composição da Camada HAL (Nível 1)
- **Escolha**: A HAL conterá exatamente 6 abstrações de periféricos do ESP32-S3 em `main/hal/`:
  1. `hal_dio_t`: GPIO digital input/output, pull-up/down, registro de ISR (`driver/gpio.h`).
  2. `hal_pwm_t`: Geração PWM de 20 kHz via periférico MCPWM (`driver/mcpwm_prelude.h`).
  3. `hal_pcnt_t`: Decodificador de quadratura X4 em hardware com filtro de glitch de 1000 ns e watchpoints em `±30000` (`driver/pulse_cnt.h`).
  4. `hal_timer_t`: Serviços de tempo monotônico e temporizador (`esp_timer` / `gptimer`).
  5. `hal_i2c_t`: Barramento I2C Master a 50 kHz com timeout explícito (`driver/i2c_master.h`).
  6. `hal_usart_t`: Canal serial binário sob `usb_serial_jtag` (com supressão de logs ASCII `esp_log_level_set("*", ESP_LOG_NONE)`).
- **Racional**: Adicionar `PWM` e `PCNT` explicitamente à HAL garante que os drivers `Motor` e `Encoder` dependam exclusivamente do Nível 1, sem vazamento de headers do ESP-IDF para o Nível 2.

### 3. Camada de Drivers (Nível 2) Desacoplada da Aplicação
- **Escolha**: Os 6 drivers em `main/drivers/` (`drv_motor_t`, `drv_encoder_t`, `drv_botao_t`, `drv_led_t`, `drv_display_t`, `drv_modbus_t`) operam apenas sobre objetos da HAL.
- **Mudança crítica no `ModbusSlave`**: Diferente do código antigo onde `modbus_slave.c` alterava estados globais e acionava emergência diretamente, `drv_modbus_t` passa a ser um driver de protocolo puro que gerencia os bancos de registradores (Holding, Input, Coils, Discrete) e processa frames via `hal_usart_t`. A `Aplicação` lê comandos do `drv_modbus_t` e escreve a telemetria nele.

### 4. Funções de Bloco (`main/blocos/control_blocks.h`)
- **Escolha**: Funções C modulares que representam blocos matemáticos de diagramas de controle:
  - Algébricos (sem estado): `blk_sum`, `blk_sum3`, `blk_gain`, `blk_clamp`, `blk_deadband`, `blk_saturation`.
  - Dinâmicos (com struct de estado própria): `blk_integrator_aw` (com congelamento anti-windup), `blk_derivative` (com proteção de 1º ciclo sem derivative kick), `blk_lowpass_ema` (filtro IIR exponencial de 1ª ordem).
- **Racional**: Permite ler e modificar a malha fechada dentro da `GuiaLinear` exatamente como um diagrama de blocos do Simulink.

### 5. Separação no Nível 3 (Máquina): `ServoMotor` (Bruto) vs. `GuiaLinear` (Linear + Autônoma)
- **Escolha**:
  - `maq_servo_motor_t`: Compõe `drv_motor_t` + `drv_encoder_t`. Trabalha apenas com esforço percentual (`-100%..+100%`) e pulsos brutos de encoder (`int32_t`).
  - `maq_guia_linear_t`: Compõe `maq_servo_motor_t` + `drv_botao_t` (Sensor Home GPIO 37) + `Funções de Bloco` + `burst_buffer_t` (`825` amostras).
  - A `GuiaLinear` executa autonomamente em seu passo de 100 Hz (`step_100hz`):
    1. Cinemática (`pulsos -> mm` via `blk_gain` com `0.0424115 mm/pulso`) e velocidade (`blk_derivative` + `blk_lowpass_ema`).
    2. Controle PID em malha fechada via funções de bloco.
    3. Procedimento de **Homing** (`-60%` até acionar o sensor Home, freio, zeramento de encoder e blocos).
    4. Procedimento de **Ensaio de Malha Aberta** (`BRAKE` em 80% do curso ou `COAST` até parada natural) e gravação direta do **Burst Buffer a 100 Hz**.

### 6. Fronteira de Concorrência FreeRTOS entre `Aplicação` (Nível 4) e `GuiaLinear` (Nível 3)
- **Escolha**:
  - A `GuiaLinear` e todas as camadas abaixo dela (`ServoMotor`, `Blocos`, `Motor`, `Encoder`, `HAL`) não utilizam tasks internas; a `GuiaLinear` expõe seu passo determinístico `step_100hz(&guia, 0.01f)` e métodos de comando/telemetria protegidos por spinlock/mutex leve na fronteira.
  - O `AppController` (`main/app/`) gerencia as Tasks do FreeRTOS:
    - **Task Core 1 (100 Hz, Prioridade 10)**: Chama `guia.step_100hz(&guia, 0.01f)` a cada `10 ms` e intercepta notificações diretas da ISR de Emergência (GPIO 12).
    - **Task Core 0 (Supervisão/Comunicação/IHM)**: Executa `modbus.poll(&modbus)`, lê botões de painel (`Start` GPIO 11, `Emergência` GPIO 12, `Safety Enable` GPIO 13), processa a Máquina de Estados (`IDLE`, `MOVING`, `HOMING`, `OPEN_LOOP_TEST`, `EMERGENCY`), envia setpoints/comandos para a `GuiaLinear` e atualiza `Display` (10 Hz) e `Led`.

## Risks / Trade-offs

- **[Risco] Perda de ajustes finos de hardware durante a reescrita total** → Mitigação: Preservar rigorosamente as constantes validadas em bancada:
  - Motor PWM: GPIO 4 (20 kHz), IN1: GPIO 5, IN2: GPIO 6.
  - Encoder PCNT: GPIO 14 (A), GPIO 15 (B), glitch 1000 ns, watchpoints `±30000`, `MM_PER_COUNT = 0.0424115f`.
  - Botões/Sensores: Start GPIO 11 (active-high, pull-down), Emergência GPIO 12 (active-high, pull-down, ISR), Safety Enable GPIO 13 (pull-up), Home GPIO 37 (active-high com pull-up interno).
  - IHM: SDA GPIO 1, SCL GPIO 2 (50 kHz, addr `0x27`), LED GPIO 7.
- **[Risco] Concorrência no acesso ao Burst Buffer durante leitura Modbus** → Mitigação: O `ModbusSlave` só lê amostras indexadas do `burst_buffer_t` da `GuiaLinear` quando o ensaio não está em `BURST_STATUS_CAPTURING` (ou lê via snapshot atômico da amostra indexada).

## Migration Plan

1. Remover os arquivos antigos de `main/src/` e `main/include/`.
2. Criar a nova árvore de diretórios em `main/`: `hal/`, `drivers/`, `blocos/`, `maquina/`, `app/`.
3. Implementar de baixo para cima: Nível 1 (`HAL`) -> Nível 2 (`Drivers`) -> `Blocos de Controle` -> Nível 3 (`ServoMotor` e `GuiaLinear`) -> Nível 4 (`AppController` e `main.c`).
4. Atualizar `main/CMakeLists.txt` com os novos arquivos fonte e diretórios de include.
5. Compilar com `idf.py build` para validar zero erros/warnings no toolchain ESP-IDF.
