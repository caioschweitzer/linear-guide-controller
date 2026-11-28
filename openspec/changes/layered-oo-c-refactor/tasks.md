# Tasks

## 1. Limpeza do Código Legado e Estruturação de Diretórios

- [x] 1.1 Remover todos os arquivos legados de `main/src/`, `main/include/` e `main/motor_mcpwm.h`, e verificar que nenhum arquivo `.c` ou `.h` antigo permanece em `main/`.
- [x] 1.2 Criar a nova árvore de diretórios `main/hal/`, `main/drivers/`, `main/blocos/`, `main/maquina/` e `main/app/`, e atualizar `main/CMakeLists.txt` para registrar os novos diretórios e dependências do ESP-IDF (`driver`, `esp_timer`, `freertos`).

## 2. Nível 1: Camada de Abstração de Hardware (HAL)

- [x] 2.1 Implementar `main/hal/hal_dio.h` e `main/hal/hal_dio.c` com struct `hal_dio_t` e ponteiros de função (`.init`, `.read`, `.write`, `.toggle`, `.attach_isr`), verificando ausência de `#ifdef HOST_TEST`.
- [x] 2.2 Implementar `main/hal/hal_pwm.h` e `main/hal/hal_pwm.c` com struct `hal_pwm_t` encapsulando o periférico MCPWM a 20 kHz e ponteiros de função (`.init`, `.set_duty`), verificando clamp em `[0.0%, 100.0%]`.
- [x] 2.3 Implementar `main/hal/hal_pcnt.h` e `main/hal/hal_pcnt.c` com struct `hal_pcnt_t` encapsulando PCNT X4 em hardware, filtro de glitch de 1000 ns, watchpoints `±30000` e ponteiros de função (`.init`, `.get_count`, `.clear`).
- [x] 2.4 Implementar `main/hal/hal_timer.h` e `main/hal/hal_timer.c` com struct `hal_timer_t` e ponteiros de função (`.init`, `.get_time_ms`, `.get_time_us`).
- [x] 2.5 Implementar `main/hal/hal_i2c.h` e `main/hal/hal_i2c.c` com struct `hal_i2c_t` encapsulando I2C Master a 50 kHz com timeout explícito e ponteiros de função (`.init`, `.write_bytes`).
- [x] 2.6 Implementar `main/hal/hal_usart.h` e `main/hal/hal_usart.c` com struct `hal_usart_t` encapsulando `usb_serial_jtag` (com supressão de logs ASCII) e ponteiros de função (`.init`, `.read`, `.write`).

## 3. Nível 2: Camada de Drivers de Dispositivos

- [x] 3.1 Implementar `main/drivers/drv_motor.h` e `main/drivers/drv_motor.c` compondo `hal_pwm_t` + 2x `hal_dio_t` (`IN1`, `IN2`) com ponteiros de função (`.init`, `.set_effort`, `.brake`, `.coast`) e short-brake na reversão de direção.
- [x] 3.2 Implementar `main/drivers/drv_encoder.h` e `main/drivers/drv_encoder.c` compondo `hal_pcnt_t` com ponteiros de função (`.init`, `.get_pulses`, `.reset`).
- [x] 3.3 Implementar `main/drivers/drv_botao.h` e `main/drivers/drv_botao.c` compondo `hal_dio_t` com suporte a polaridade ativa (`active_high`) e ponteiros de função (`.init`, `.is_pressed`, `.attach_isr`).
- [x] 3.4 Implementar `main/drivers/drv_led.h` e `main/drivers/drv_led.c` compondo `hal_dio_t` com ponteiros de função (`.init`, `.set`, `.toggle`, `.update_blink`).
- [x] 3.5 Implementar `main/drivers/drv_display.h` e `main/drivers/drv_display.c` compondo `hal_i2c_t` (HD44780 16x2 via PCF8574 `0x27` com reconexão automática) e ponteiros de função (`.init`, `.write_lines`).
- [x] 3.6 Implementar `main/drivers/drv_modbus.h` e `main/drivers/drv_modbus.c` compondo `hal_usart_t`, mantendo o mapa completo de registradores (Holding `0x0000..0x000E`, Input `0x0000..0x0010`, Coils `0x0000..0x0002`, Discrete `0x0000..0x0002`), CRC-16 e ponteiros de função (`.init`, `.poll`, getters/setters de registradores) sem acoplamento com estados da aplicação.

## 4. Funções de Bloco (Diagrama de Blocos de Controle)

- [x] 4.1 Implementar `main/blocos/control_blocks.h` e `main/blocos/control_blocks.c` com os blocos algébricos (`blk_sum`, `blk_sum3`, `blk_gain`, `blk_clamp`, `blk_deadband`, `blk_saturation`) e blocos com estado (`blk_integrator_aw`, `blk_derivative`, `blk_lowpass_ema`) incluindo suas funções de reset.

## 5. Nível 3: Camada de Máquina (`ServoMotor` e `GuiaLinear`)

- [x] 5.1 Implementar `main/maquina/maq_servo_motor.h` e `main/maquina/maq_servo_motor.c` compondo `drv_motor_t` e `drv_encoder_t` (angular/bruto) com ponteiros de função (`.init`, `.set_effort`, `.brake`, `.coast`, `.get_pulses`, `.zero_encoder`).
- [x] 5.2 Implementar `main/maquina/maq_guia_linear.h` e `main/maquina/maq_guia_linear.c` compondo `maq_servo_motor_t`, `drv_botao_t` (Home GPIO 37), estados dos blocos de controle e `burst_buffer_t` (`825` amostras), implementando `.step_100hz` com a malha fechada em blocos fio-a-fio, rotina autônoma de Homing (`-60%` até sensor Home), rotina autônoma de Ensaio de Malha Aberta (`BRAKE` 80% e `COAST` até parada natural) e gravação do Burst Buffer a 100 Hz.

## 6. Nível 4: Camada de Aplicação e Concorrência FreeRTOS

- [x] 6.1 Implementar `main/app/app_controller.h` e `main/app/app_controller.c` com a fronteira FreeRTOS entre `Aplicação` (Core 0: FSM `IDLE/MOVING/HOMING/OPEN_LOOP_TEST/EMERGENCY`, `drv_modbus_t`, `drv_display_t`, `drv_led_t`, botões `Start` GPIO 11, `Emergência` GPIO 12 e `Safety Enable` GPIO 13) e `GuiaLinear` (Core 1: task determinística de 100 Hz com notificação de ISR de emergência).
- [x] 6.2 Implementar `main/app/main.c` (`app_main`) instanciando e inicializando o `app_controller_t`, e validar que não existe nenhuma ocorrência de `HOST_TEST` em `main/` (`grep -rn "HOST_TEST" main/`).
