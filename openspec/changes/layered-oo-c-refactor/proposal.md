# Proposal

## Why

O firmware atual mistura acesso direto a periféricos, lógica de protocolo Modbus, máquina de estados, ensaio de malha aberta e controle PID em um loop monolítico no `main.c`, além de poluir todos os módulos com diretivas `#ifdef HOST_TEST` para simulação no PC. Uma refatoração completa para uma arquitetura em 4 níveis de abstração (`HAL`, `Driver`, `Máquina`, `Aplicação`) orientada a objetos em C (structs com ponteiros para funções como métodos) combinada com funções de diagrama de blocos torna o controle determinístico, modular, legível como um diagrama de engenharia de controle e facilmente extensível no hardware real ESP32-S3.

## What Changes

- **BREAKING**: Remoção completa dos arquivos legados em `main/src/` e `main/include/` e eliminação total de códigos e macros de compatibilidade para testes em PC (`#ifdef HOST_TEST`).
- Criação do **Nível 1 - HAL (`main/hal/`)** orientado a objetos em C (ponteiros de função direto na struct) encapsulando o ESP-IDF para: `DIO` (GPIO e interrupções), `PWM` (MCPWM), `PCNT` (contador de quadratura X4), `Timer` (GPTimer), `I2C` (Master) e `USART` (USB-Serial-JTAG / UART).
- Criação do **Nível 2 - DRIVER (`main/drivers/`)** orientado a objetos em C utilizando exclusivamente a HAL: `ModbusSlave`, `Motor`, `Encoder`, `Display`, `Botao` e `Led`.
- Criação do módulo de **Funções de Bloco (`main/blocos/`)** para representar diagramas de blocos de controle fio-a-fio (`blk_sum`, `blk_sum3`, `blk_gain`, `blk_clamp`, `blk_deadband`, `blk_integrator_aw`, `blk_derivative`, `blk_lowpass_ema`, `blk_saturation`).
- Criação do **Nível 3 - MÁQUINA (`main/maquina/`)** com dois objetos compostos:
  - `ServoMotor` (angular/bruto: compõe `Motor` + `Encoder`, atua em esforço `-100%..+100%` e lê/zera pulsos brutos).
  - `GuiaLinear` (compõe `ServoMotor` + `Botao` de Home + `Funções de Bloco`; executa a malha fechada de posição a 100 Hz, gerencia internamente as rotinas de `Homing` e `Ensaio de Malha Aberta` nos modos Brake/Coast e preenche o `Burst Buffer` a 100 Hz).
- Criação do **Nível 4 - APLICAÇÃO (`main/app/`)**: gerencia a concorrência FreeRTOS na fronteira entre a `Aplicação` e a `GuiaLinear`, opera a máquina de estados principal (`IDLE`, `MOVING`, `HOMING`, `OPEN_LOOP_TEST`, `EMERGENCY`), processa `ModbusSlave` e botões de painel (`Start`, `Emergência`, `Safety Enable`), envia setpoints/comandos para a `GuiaLinear` e atualiza `Display` e `Led`.
- Preservação integral do contrato externo de hardware (pinout ESP32-S3 e polaridades) e do mapa de registradores Modbus RTU para manter compatibilidade direta com o supervisório SCADA Python (`tools/supervisory/`).

## Capabilities

### New Capabilities
- `hal-abstraction-layer`: Camada de abstração de hardware (HAL) orientada a objetos em C (`DIO`, `PWM`, `PCNT`, `Timer`, `I2C`, `USART`) com ponteiros de função diretamente nas structs.
- `device-drivers-layer`: Camada de drivers de dispositivos (`Motor`, `Encoder`, `Botao`, `Led`, `Display`, `ModbusSlave`) construída sobre a HAL usando structs com ponteiros de função.
- `control-block-functions`: Funções de bloco modulares em C que mimetizam blocos matemáticos de diagramas de controle (somador, ganho, saturador, zona morta, integrador com anti-windup, derivador e filtro passa-baixa EMA).
- `machine-abstraction-layer`: Objetos de máquina física `ServoMotor` (angular/bruto) e `GuiaLinear` (cinemática linear, malha de controle em blocos, Homing, Ensaio de Malha Aberta e captura de Burst Buffer a 100 Hz).
- `application-orchestrator`: Camada de aplicação responsável pela máquina de estados do sistema, fronteira de concorrência FreeRTOS (Core 0 / Core 1), integração com Modbus RTU, IHM local e envio de setpoints/comandos para a `GuiaLinear`.

### Modified Capabilities

## Impact

- **`main/`**: Reestruturação completa do diretório `main/` em subdiretórios por camada (`hal/`, `drivers/`, `blocos/`, `maquina/`, `app/`) e atualização do `main/CMakeLists.txt`.
- **Concorrência e Tempo Real**: Isolamento do FreeRTOS na fronteira entre `Aplicação` e `GuiaLinear` (Core 1 dedicado ao passo determinístico de 100 Hz da `GuiaLinear`; Core 0 dedicado à supervisão, Modbus e IHM na `Aplicação`).
- **Supervisório SCADA (`tools/supervisory/`)**: Sem impacto de protocolo — o mapa de registradores Holding, Input, Coils e Discrete Inputs do `ModbusSlave` permanece idêntico.
