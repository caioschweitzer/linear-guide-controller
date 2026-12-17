# 02 — Arquitetura e Engenharia de Software

## 1. Estilo Arquitetural: 4 Camadas + Blocos Funcionais

O firmware embarcado é organizado segundo uma **arquitetura em 4 camadas hierárquicas estritas**, complementada por uma biblioteca funcional pura/com estado para blocos de controle (`blocos/`). Cada camada só pode depender da camada imediatamente inferior (ou de interfaces na sua fronteira), garantindo baixo acoplamento, alta testabilidade e isolamento do hardware específico do ESP32-S3.

```mermaid
flowchart TB
    L4["<b>Nível 4 — Aplicação (main/app/)</b><br/>main.c, app_controller.h/.c<br/>FSM global, tasks FreeRTOS, orquestração, IHM, DI"]
    L3["<b>Nível 3 — Máquina (main/maquina/)</b><br/>guia_linear.h/.c, servo_motor.h/.c<br/>Cinemática, malha PID, homing, fronteira thread-safe"]
    LB["<b>Biblioteca — Blocos (main/blocos/)</b><br/>control_blocks.h/.c<br/>Funções algébricas e dinâmicas (sem OO/ponteiros)"]
    L2["<b>Nível 2 — Drivers (main/drivers/)</b><br/>motor, encoder, botao, led, display,<br/>wiz_eth, modbus_if, modbus_regs, modbus_rtu, modbus_tcp"]
    L1["<b>Nível 1 — HAL (main/hal/)</b><br/>dio, pwm, pcnt, timer, i2c, usart, spi<br/>Wrappers finos sobre ESP-IDF"]
    IDF["<b>ESP-IDF 6.0 / FreeRTOS / Componentes</b><br/>esp_driver_*, esp_eth, esp_netif, esp-modbus, w5500"]

    L4 --> L3
    L4 --> L2
    L3 --> L2
    L3 --> LB
    L2 --> L1
    L1 --> IDF
    L4 -.-> IDF
    L2 -.-> IDF
```

### Responsabilidades por Camada

| Camada | Diretório | Papel Principal | Dependências Permitidas |
| :--- | :--- | :--- | :--- |
| **Nível 1 — HAL** | `main/hal/` | Encapsular periféricos do ESP-IDF (`gpio`, `mcpwm`, `pcnt`, `i2c_master`, `usb_serial_jtag`, `spi_master`, `esp_timer`). | ESP-IDF, FreeRTOS |
| **Nível 2 — Drivers** | `main/drivers/` | Abstrair dispositivos físicos/lógicos (motor, encoder, botão, LED, LCD, W5500, Modbus RTU/TCP) e o banco de registradores. | HAL, ESP-IDF (para `w5500`/`esp-modbus`) |
| **Blocos de Controle** | `main/blocos/` | Prover primitivas matemáticas de controle digital (soma, ganho, saturação, deadband, integrador anti-windup, derivada, EMA). | Apenas libc (`math.h`, `stddef.h`) |
| **Nível 3 — Máquina** | `main/maquina/` | Compor sub-máquinas (`servo_motor_t`) e a máquina principal (`guia_linear_t`), integrando cinemática, PID, homing e lock de concorrência. | Drivers, Blocos, FreeRTOS (`portMUX`) |
| **Nível 4 — Aplicação** | `main/app/` | Composição raiz (*Composition Root* em `main.c`), seleção de transporte via Kconfig, criação das tasks FreeRTOS, FSM global e integração IHM/Modbus. | Máquina, Drivers, FreeRTOS, ESP-IDF |

---

## 2. Paradigma OO-C: "Padrão A"

Embora escrito em **C puro (C11 com `<stdatomic.h>`)**, o firmware aplica princípios de **Orientação a Objetos** (encapsulamento, composição, polimorfismo por interface e injeção de dependência) utilizando uma convenção chamada no código de **Padrão A**:

1. **Ponteiros de função embutidos diretamente na `struct`:** Em vez de uma `vtable` separada (o que economizaria alguns bytes de RAM em milhares de instâncias), cada objeto guarda seus próprios ponteiros de função. Como o sistema possui poucas instâncias estáticas (1 motor, 1 encoder, 4 botões, 1 LED, etc.), isso reduz uma indireção e mantém a sintaxe simples.
2. **Construtor explícito `*_create(self, ...)`:** Inicializa os atributos de configuração, invoca os construtores dos objetos filhos embutidos (composição) e vincula os ponteiros de função às implementações `static` do arquivo `.c`. **Não acessa hardware** (não configura pinos nem instala drivers).
3. **Inicializador separado `self->init(self)`:** Executa a configuração real do hardware/periféricos e retorna `esp_err_t`. Permite separar a montagem da árvore de objetos da sequência de inicialização de hardware.
4. **Encapsulamento por ligação interna:** Todas as implementações de métodos são declaradas `static` nos arquivos `.c` (ex.: `motor_set_effort_impl`), ocultando detalhes privados fora da unidade de tradução.
5. **Ponteiro explícito `self`:** Todo método recebe `struct foo_s *self` como primeiro parâmetro (ex.: `self->servo.set_effort(&self->servo, effort)`).
6. **Alocação 100% estática:** Nenhuma função do projeto chama `malloc` ou `free`. A instância raiz `static app_controller_t g_app;` (em `main.c`) contém por valor `guia_linear_t`, `display_t`, `led_t`, `botao_t`, que por sua vez contêm `servo_motor_t`, `motor_t`, `encoder_t`, `pwm_t`, `dio_t`, `pcnt_t`, `i2c_t`, etc. Isso garante determinismo de memória e elimina fragmentação de heap.

> **Exceção deliberada:** `main/hal/timer.h` (`millis`, `micros`, `delay_us`) e `main/blocos/control_blocks.h` usam funções C diretas (sem ponteiros de função) para evitar overhead em operações matemáticas e de temporização chamadas a `1000 Hz`.

---

## 3. Polimorfismo e Injeção de Dependência (DI)

O ponto de maior desacoplamento do firmware é o subsistema **Modbus**. A aplicação (`app_controller_t`) não sabe nem depende se a comunicação ocorre via **USB Serial JTAG (RTU)** ou **Ethernet W5500 (TCP)**.

- **Interface (`modbus_if_t`):** Define o contrato com dois ponteiros de contexto (`void *ctx` para o transporte e `mb_reg_bank_t *regs` para o banco de registradores) e ponteiros de função para `init`, `poll` e operações de domínio (`pop_command`, `get_setpoint`, `get_pid_gains`, `set_telemetry`, etc.).
- **Helper de ligação (`modbus_if_bind_bank`):** Função `static inline` em `modbus_if.h` que reutiliza as 6 funções comuns de manipulação de `mb_reg_bank_t` (`modbus_regs.c`) em ambos os drivers, variando apenas `init_fn` e `poll_fn` (padrão *Strategy* / *Template* via composição).
- **Implementações concretas:**
  - `modbus_rtu_t` embute `modbus_if_t iface`, `mb_reg_bank_t regs` e `usart_t usart`.
  - `modbus_tcp_t` embute `modbus_if_t iface`, `mb_reg_bank_t regs` e recebe `esp_netif_t *netif` injetado de `wiz_eth_t`.
- **Composition Root (`main/app/main.c`):** Decide em tempo de compilação (`#if defined(CONFIG_MODBUS_TRANSPORT_WIZ_TCP)`) qual driver instanciar e injeta `&iface` em `app_controller_create(&g_app, mb_if)`.

```mermaid
flowchart LR
    MAIN["main.c<br/>(Composition Root)"]
    KCFG["Kconfig / sdkconfig<br/>MODBUS_TRANSPORT"]
    RTU["modbus_rtu_t"]
    TCP["modbus_tcp_t"]
    ETH["wiz_eth_t"]
    IF["modbus_if_t<br/>(Interface)"]
    REGS["mb_reg_bank_t<br/>(Shared Logic)"]
    APP["app_controller_t"]

    KCFG -.-> MAIN
    MAIN -->|RTU| RTU
    MAIN -->|TCP| ETH
    MAIN -->|TCP| TCP
    ETH -->|esp_netif_t*| TCP
    RTU -->|implementa| IF
    TCP -->|implementa| IF
    RTU --> REGS
    TCP --> REGS
    MAIN -->|injeta *modbus_if_t| APP
    APP -->|usa| IF
```

---

## 4. Estrutura de Diretórios e Arquivos

```text
controlador_guia_linear/
├── CMakeLists.txt                  # Projeto raiz ESP-IDF ("controlador_guia_linear")
├── README.md                       # Instruções rápidas de build/execução
├── dependencies.lock               # Versões travadas: IDF 6.0.0, esp-modbus 2.1.3, w5500 1.0.1
├── sdkconfig                       # Configuração ativa compilada (ESP32-S3, TCP ativo)
├── start_supervisory.sh            # Script de inicialização do SCADA (venv, Qt/Wayland/X11)
├── .devcontainer/                  # Ambiente containerizado ESP-IDF (Docker + VS Code)
│   ├── Dockerfile
│   └── devcontainer.json
├── main/                           # Componente principal do firmware
│   ├── CMakeLists.txt              # Registro de SRCS, INCLUDE_DIRS e REQUIRES
│   ├── idf_component.yml           # Manifesto de dependências gerenciadas
│   ├── Kconfig.projbuild           # Menu de configuração (transporte Modbus e IP estático)
│   ├── hal/                        # Nível 1: abstração de periféricos
│   │   ├── dio.{h,c}               # GPIO digital + ISR
│   │   ├── pwm.{h,c}               # MCPWM (timer, operator, comparator, generator)
│   │   ├── pcnt.{h,c}              # Pulse Counter quadratura 4x + overflow ISR
│   │   ├── timer.{h,c}             # millis(), micros(), delay_us()
│   │   ├── i2c.{h,c}               # I2C Master (driver v2 i2c_master.h)
│   │   ├── usart.{h,c}             # USB Serial JTAG nativo (bloqueio/timeout)
│   │   └── spi.{h,c}               # Barramento SPI Master com DMA automático
│   ├── drivers/                    # Nível 2: drivers de dispositivos e protocolo
│   │   ├── motor.{h,c}             # Ponte H (PWM + IN1/IN2) com freio em reversão
│   │   ├── encoder.{h,c}           # Encoder com sinal de direção e offset
│   │   ├── botao.{h,c}             # Entrada digital com polaridade (active-high/low)
│   │   ├── led.{h,c}               # LED com máquina de pisca não-bloqueante
│   │   ├── display.{h,c}           # LCD 16x2 HD44780 via PCF8574 (I2C 4-bit)
│   │   ├── wiz_eth.{h,c}           # WIZ550io (W5500) Ethernet + IP estático
│   │   ├── modbus_if.h             # Interface abstrata Modbus + bind helper
│   │   ├── modbus_regs.{h,c}       # Mapa de registradores + conversão Float32
│   │   ├── modbus_rtu.{h,c}        # Escravo Modbus RTU próprio (CRC-16)
│   │   └── modbus_tcp.{h,c}        # Escravo Modbus TCP via esp-modbus
│   ├── blocos/                     # Biblioteca de controle digital
│   │   └── control_blocks.{h,c}    # Blocos algébricos e dinâmicos (PID/EMA)
│   ├── maquina/                    # Nível 3: domínio eletromecânico
│   │   ├── servo_motor.{h,c}       # Combinação motor_t + encoder_t
│   │   └── guia_linear.{h,c}       # Cinemática, PID, homing, telemetria, spinlock
│   └── app/                        # Nível 4: aplicação
│       ├── app_controller.{h,c}    # FSM, tasks FreeRTOS, ISR emergência, IHM
│       └── main.c                  # app_main() — Composition Root
├── tools/                          # Ferramentas de host
│   ├── requirements_supervisory.txt # Dependências Python (PyQt6, pyqtgraph, pymodbus, pyserial)
│   └── supervisory/                # Aplicação SCADA desktop
│       ├── __init__.py
│       ├── main.py                 # Entry point PyQt6
│       ├── modbus_worker.py        # QThread de comunicação Modbus TCP + polling
│       └── ui_main.py              # Janela principal, widgets, gráficos, temas
└── docs/                           # Esta documentação
```

---

## 5. Sistema de Build e Dependências

- **CMake:** Versão mínima `3.22`. O arquivo `main/CMakeLists.txt` compila **todos** os 21 arquivos `.c` (incluindo `modbus_rtu.c`, `modbus_tcp.c` e `wiz_eth.c` independentemente da escolha no Kconfig; o linker descarta símbolos não referenciados).
- **Componentes ESP-IDF requeridos (`REQUIRES`):** `freertos`, `driver`, `esp_driver_gpio`, `esp_driver_mcpwm`, `esp_driver_pcnt`, `esp_driver_i2c`, `esp_driver_uart`, `esp_driver_usb_serial_jtag`, `esp_driver_spi`, `esp_eth`, `esp_netif`, `esp_event`, `esp_timer`, `log`, `espressif__esp-modbus`, `espressif__w5500`.
- **Dependências gerenciadas (`dependencies.lock`):**
  - `idf`: `6.0.0` (alvo `esp32s3`)
  - `espressif/esp-modbus`: `2.1.3`
  - `espressif/w5500`: `1.0.1`
- **Otimização de compilador:** `CONFIG_COMPILER_OPTIMIZATION_DEBUG=y` (`-Og`) com asserções habilitadas (`CONFIG_COMPILER_OPTIMIZATION_ASSERTION_LEVEL=2`).

---

## 6. Evolução Histórica Relevante (Git)

O histórico recente do repositório explica o estado atual da arquitetura:
1. **`a534154`:** Refatoração do firmware para arquitetura de 4 camadas OO-C e blocos de controle funcionais.
2. **`64c448e` / `c0674f0`:** Migração da malha de controle para `1 ms` (`1000 Hz`), polling Modbus a `100 Hz`, PID com 6 casas decimais no SCADA e debounce de emergência de `10 ms`.
3. **`3ec9ed0` / `a20712e`:** Introdução do driver WIZ550io (W5500) e injeção de dependência Modbus (RTU/TCP via Kconfig).
4. **`f5ebb9d`:** Renomeação da task de controle do Core 1 para `GuiaControl1kHz`.
5. **`bf45f0f`:** Simplificação do branch `master` como controlador básico (remoção de trajetória senoidal e modo *open-loop burst*, mantidos em `feat/full-implementation`).
6. **`e69b0cc`:** Limpeza do supervisório e remoção de documentações antigas, specs e testes.
