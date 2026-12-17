# Documentação Completa — Controlador de Guia Linear (ESP32-S3)

Esta é a documentação técnica integral do sistema **Controlador de Guia Linear (`controlador_guia_linear`)**, cobrindo o problema de engenharia, requisitos, arquitetura de software, catálogo completo de classes/estruturas e suas relações, escalonamento FreeRTOS/núcleos do ESP32-S3, malha de controle e cinemática, hardware e protocolos de comunicação (Modbus RTU/TCP), aplicação supervisória SCADA (Python/PyQt6), guia operacional e auditoria técnica do código atual.

> **Base de referência:** Repositório `controlador_guia_linear` (alvo `esp32s3`, ESP-IDF `6.0.0`, `espressif/esp-modbus 2.1.3`, `espressif/w5500 1.0.1`). Todas as informações, números, pinos, equações e observações foram extraídos diretamente do código-fonte e de `sdkconfig`.

---

## Visão Geral do Sistema

O sistema controla o posicionamento linear de precisão de um atuador eletromecânico de curso útil de **670 mm**, acionado por motor DC via ponte H (PWM a **20 kHz**) com realimentação de posição por encoder rotativo em quadratura (**4× via PCNT em hardware**) e sensor óptico/mecânico de fim de curso (*home*).

- **Firmware embarcado (C / ESP-IDF / FreeRTOS):** Executado em um **ESP32-S3 dual-core**, estruturado em **4 camadas orientadas a objetos em C (Padrão A)** com alocação 100% estática, separando o controle determinístico em tempo real (**Core 1 a 1000 Hz**) da supervisão, IHM local (LCD 16×2 I2C, botões, LED) e comunicação industrial (**Core 0**).
- **Comunicação industrial:** Interface **Modbus Slave** agnóstica ao transporte (injeção de dependência), suportando **Modbus RTU** sobre USB Serial JTAG nativo ou **Modbus TCP** sobre Ethernet **WIZ550io (W5500 via SPI2)**, selecionado em tempo de compilação via Kconfig.
- **Supervisório SCADA (Python / PyQt6 / PyQtGraph):** Interface desktop para comando remoto, sintonia de ganhos PID, visualização em tempo real de posição, setpoint, erro, velocidade, esforço PWM e estado dos sinais digitais de segurança.

```mermaid
flowchart LR
    subgraph PC["Estação de Operação (PC)"]
        UI["Supervisório SCADA<br/>PyQt6 + PyQtGraph"]
        MW["ModbusWorker<br/>(QThread)"]
        UI <--> MW
    end

    subgraph ESP["ESP32-S3 (Dual-Core @ 160 MHz)"]
        subgraph C0["Core 0 — Supervisão"]
            SUP["AppSupervision<br/>FSM, IHM, Modbus"]
        end
        subgraph C1["Core 1 — Tempo Real (1 kHz)"]
            CTRL["GuiaControl1kHz<br/>PID, Cinemática, Homing"]
        end
        SUP <-->|"portMUX / _Atomic"| CTRL
    end

    subgraph HW["Hardware / Planta"]
        IHM["LCD 16x2 I2C<br/>LED & Botões"]
        MOT["Ponte H + Motor DC<br/>(MCPWM 20 kHz)"]
        ENC["Encoder Quadratura<br/>(PCNT 4x)"]
        HOME["Sensor Home<br/>(GPIO 37)"]
        ETH["WIZ550io W5500<br/>(SPI2) ou USB JTAG"]
    end

    MW <-->|"Modbus TCP / RTU"| ETH
    ETH <--> SUP
    SUP <--> IHM
    CTRL --> MOT
    ENC --> CTRL
    HOME --> CTRL
```

---

## Mapa da Documentação

| # | Documento | Conteúdo Principal |
| :-: | :--- | :--- |
| 01 | [01-problema-e-requisitos.md](01-problema-e-requisitos.md) | Definição do problema, objetivos, escopo, requisitos (RF/RNF/segurança), restrições e dimensões mecânicas/layout físico da bancada. |
| 02 | [02-arquitetura-e-engenharia-de-software.md](02-arquitetura-e-engenharia-de-software.md) | Arquitetura em 4 camadas, padrão OO-C (Padrão A), injeção de dependência, organização de arquivos, build e decisões de engenharia. |
| 03 | [03-classes-e-relacoes.md](03-classes-e-relacoes.md) | Catálogo completo de todas as classes (structs OO-C e Python), atributos, métodos e diagramas UML de composição/dependência. |
| 04 | [04-rtos-nucleos-e-concorrencia.md](04-rtos-nucleos-e-concorrencia.md) | Distribuição Core 0 / Core 1, tasks FreeRTOS e ESP-IDF, ISRs, primitivas de sincronização, diagramas de sequência e watchdogs. |
| 05 | [05-controle-cinematica-e-fsm.md](05-controle-cinematica-e-fsm.md) | Blocos de controle, equações matemáticas do PID com anti-windup e filtragem, cinemática, FSM, homing e reversão de motor. |
| 06 | [06-hardware-pinout-e-protocolos.md](06-hardware-pinout-e-protocolos.md) | Pinout do ESP32-S3, esquemáticos elétricos (E-Stop/Home), periféricos, W5500, fluxo de dados e mapa de registradores Modbus. |
| 07 | [07-supervisorio-scada.md](07-supervisorio-scada.md) | Aplicação desktop Python/PyQt6: arquitetura, worker de rede, widgets, gráficos, temas, polling e script de inicialização. |
| 08 | [08-operacao-build-e-auditoria-tecnica.md](08-operacao-build-e-auditoria-tecnica.md) | Guia de build, configuração Kconfig, operação, checklist de validação em bancada e auditoria técnica (riscos e dívidas técnicas). |
| PDF | [esp32-s3_datasheet_en.pdf](esp32-s3_datasheet_en.pdf) | Datasheet oficial do microcontrolador ESP32-S3 (restaurado do histórico Git `e69b0cc~1`). |

---

## Resumo Rápido de Parâmetros-Chave

| Parâmetro | Valor Atual | Origem |
| :--- | :--- | :--- |
| Microcontrolador | ESP32-S3 (Xtensa Dual-Core, 160 MHz) | `sdkconfig` |
| Framework | ESP-IDF `6.0.0` (FreeRTOS `1000 Hz`) | `dependencies.lock`, `sdkconfig` |
| Frequência da malha de controle | `1000 Hz` (`dt = 0.001 s`) — Core 1 | `main/app/app_controller.c` |
| Curso útil máximo | `670.0 mm` | `main/maquina/guia_linear.h` |
| Fator de escala do encoder | `0.0424115 mm/pulso` (`~15.798 pulsos` totais) | `main/maquina/guia_linear.h` |
| Frequência PWM do motor | `20 kHz` (resolução interna `10 MHz`, `500 ticks`) | `main/app/app_controller.h`, `main/hal/pwm.h` |
| Ganhos PID padrão | `Kp = 2.0`, `Ki = 0.5`, `Kd = 0.05` | `main/maquina/guia_linear.c`, `main/drivers/modbus_regs.c` |
| Banda morta (*deadband*) | `0.05 mm` | `main/maquina/guia_linear.c` |
| Debounce emergência (Core 1) | `10 ms` contínuos em nível alto (`10 ticks`) | `main/app/app_controller.c` |
| Debounce botão Start (Core 0) | `50 ms` | `main/app/app_controller.c` |
| Transporte Modbus ativo (`sdkconfig`) | `MODBUS_TRANSPORT_WIZ_TCP` (`192.168.1.100:502`, ID `1`) | `sdkconfig` |
| Transporte padrão (`Kconfig.projbuild`) | `MODBUS_TRANSPORT_RTU` (USB JTAG, `115200 8N1`, ID `1`) | `main/Kconfig.projbuild` |
| Atualização LCD 16×2 I2C | `2 Hz` (`500 ms`), endereço `0x27`, `50 kHz` | `main/app/app_controller.c`, `app_controller.h` |
| Polling do supervisório | `100 Hz` (`10 ms`) rápido / `20 Hz` lento | `tools/supervisory/modbus_worker.py` |
