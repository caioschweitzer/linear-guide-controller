# 08 — Operação, Build e Auditoria Técnica

## 1. Guia de Build e Gravação (ESP32-S3)

### 1.1 Pré-requisitos
- **ESP-IDF `6.0.0`** (conforme `dependencies.lock`).
- Opcionalmente, usar o `.devcontainer/` (imagem base `espressif/idf` com `--privileged` e `udev`).

### 1.2 Configuração do Transporte Modbus
```bash
source /home/$USER/.espressif/v6.0/esp-idf/export.sh
idf.py menuconfig
```
Navegue até: **`Linear Guide Controller Configuration`** → **`Modbus Slave Transport`**:
- **`USB Serial JTAG (Modbus RTU)`** (`CONFIG_MODBUS_TRANSPORT_RTU`): usa USB nativo do ESP32-S3 (padrão no `Kconfig.projbuild`).
- **`WIZ550io W5500 Ethernet (Modbus TCP)`** (`CONFIG_MODBUS_TRANSPORT_WIZ_TCP`): **ativo atualmente no `sdkconfig`**. Permite ajustar:
  - `WIZ_ETH_STATIC_IP` (`192.168.1.100`)
  - `WIZ_ETH_STATIC_NETMASK` (`255.255.255.0`)
  - `WIZ_ETH_STATIC_GW` (`192.168.1.1`)
  - `MODBUS_TCP_PORT` (`502`)

> **Importante:** Não reduza `CONFIG_FREERTOS_HZ` abaixo de `1000` (`Component config → FreeRTOS → Kernel → Tick rate (Hz)`), pois `pdMS_TO_TICKS(1)` em `app_control_task_core1` exige 1000 Hz.

### 1.3 Compilação e Flash
```bash
idf.py build
idf.py -p /dev/ttyACM0 flash
```
*(No modo TCP, é possível acompanhar logs via `idf.py -p /dev/ttyACM0 monitor`. No modo RTU, `usart.c` desliga todos os logs com `esp_log_level_set("*", ESP_LOG_NONE)`.)*

### 1.4 Execução do Supervisório
```bash
# Criação inicial do virtualenv (se ainda não existir)
python3 -m venv .venv
.venv/bin/pip install -r tools/requirements_supervisory.txt

# Execução
./start_supervisory.sh
```
No modo TCP, configure a interface de rede do PC na mesma sub-rede estática (ex.: `192.168.1.10/24`) e conecte em `192.168.1.100`, porta `502`, Slave ID `1`.

---

## 2. Procedimento Operacional Padrão

1. **Energização:** O sistema inicia em `IDLE` (LED aceso contínuo, motor em `0%`). No modo TCP, aguarde ~1 s para o reset do W5500 e subida do link Ethernet.
2. **Referenciamento (*Homing*):** Envie `FIND HOME` (comando `4`). O carro recuará a `-60%` PWM (LED a `2 Hz`) até acionar o sensor *home* (GPIO 37), frear, zerar o encoder e voltar automaticamente a `IDLE`.
3. **Posicionamento:** Defina o setpoint (`0.00–670.00 mm`) e clique em `START MOTION` (ou pressione o botão físico Start em GPIO 11). O LED piscará a `1 Hz` durante `MOVING`.
4. **Parada:** Clique em `STOP` (comando `2`) ou pressione novamente o botão físico Start para retornar a `IDLE`.
5. **Sintonia PID:** Ajuste `Kp`, `Ki`, `Kd` (até 6 casas decimais) e clique em `APPLY PID GAINS`. *(Atenção: ganhos não são salvos em NVS; voltam a `2.0 / 0.5 / 0.05` após reinicialização.)*
6. **Emergência e Reset:** Acione o botão físico E-Stop (GPIO 12) por ≥ 10 ms ou clique em `EMERGENCY STOP`. O LED piscará a `5 Hz`. Para retornar, **libere o botão físico** e envie `RESET FAULT` (comando `3`) ou `STOP` (comando `2`).

### 2.1 Checklist de Validação em Bancada

*(O firmware em `main/` é ESP-IDF puro — todos os stubs/condicionais `#ifdef HOST_TEST` foram removidos na refatoração OO-C, devendo a validação ser feita diretamente no ESP32-S3.)*

- [ ] **Conectividade Modbus:** Iniciar `./start_supervisory.sh`, conectar ao controlador (TCP `192.168.1.100:502`, Slave ID `1`, ou RTU se compilado com `CONFIG_MODBUS_TRANSPORT_RTU`) e confirmar telemetria contínua (`pos`, `vel`, `duty`, `state = IDLE`).
- [ ] **Botão Start físico (`GPIO 11`):** Pressionar e verificar atualização do Discrete Input bit `1` e alternância `IDLE ↔ MOVING` (após debounce de `50 ms`).
- [ ] **Botão de Emergência (`GPIO 12`):** Pressionar por ≥ `10 ms` e verificar Discrete Input bit `0 = 1`, frenagem imediata do motor, estado `EMERGENCY`, LED piscando a `5 Hz` e rejeição de `START` até soltar o botão e enviar `RESET`/`STOP`.
- [ ] **Sensor *Home* (`GPIO 37`):** Acionar o sensor e verificar Discrete Input bit `3 = 1` (e testar desconexão/abertura do contato NF confirmando comportamento *fail-safe* em nível alto).
- [ ] ***Homing* autônomo (`CMD = 4`):** Confirmar recuo a `-60%` PWM até acionar o sensor *home*, frenagem imediata, zeramento da posição (`0.00 mm`) e retorno automático para `IDLE`.
- [ ] **Posicionamento em malha fechada (`CMD = 1`):** Enviar setpoint em `[0.0, 670.0] mm` (e testar clamp acima de `670.0 mm`), verificar convergência suave e esforço `0.0%` dentro da banda morta `±0.05 mm`.
- [ ] **Display LCD 16×2 I2C (`0x27`):** Verificar atualização a `2 Hz` (`P:xxx.xx mm` / `V:xxx.x S:STATE`), desconectar o barramento I2C brevemente e confirmar reconexão automática após reconectar (intervalo de `2 s`).

---

## 3. Auditoria Técnica: Riscos, Bugs e Inconsistências Encontradas

Os itens abaixo foram identificados por inspeção direta do código-fonte atual e são classificados por severidade para orientar futuras manutenções.

### 3.1 Críticos / Alta Prioridade

| # | Local | Descrição | Impacto |
| :-: | :--- | :--- | :--- |
| **A-01** | `main/app/app_controller.c:208, 297` | **`btn_safety_enable` (GPIO 13) não atua como intertravamento:** O pino é lido e publicado no Discrete Input bit 2, mas nunca é verificado para impedir `MOVING`/`HOMING` ou acionar `EMERGENCY`. | Se a segurança elétrica depender de *Software Safety Enable*, o motor continuará sendo acionado mesmo com o sinal em `0`. |
| **A-02** | `sdkconfig` (`CONFIG_LWIP_TCPIP_TASK_*`) | **Prioridade/afinidade do LwIP:** `tiT` (LwIP) roda com prioridade **`18`** e **`NO_AFFINITY` (`0x7FFFFFFF`)**, enquanto `GuiaControl1kHz` roda no Core 1 com prioridade **`10`**. | Rajadas de tráfego TCP/Ethernet podem preemptar o laço de controle de 1 kHz no Core 1, causando jitter ou atrasos de ciclo. |
| **A-03** | `main/drivers/modbus_tcp.c` e `modbus_regs.c` | **Acesso concorrente sem mutex em `mb_reg_bank_t`:** No modo TCP, a task `mb_tcp_port` (`esp-modbus`, prio 10) lê/escreve diretamente nos ponteiros registrados em `mbc_slave_set_descriptor`, enquanto `AppSupervision` (prio 5) faz `set_telemetry`, `pop_command` e *read-modify-write* em `coils` sem `mbc_slave_lock()`/`mutex`. | Risco de *word tearing* em valores `Float32` (MSW de uma amostra + LSW de outra) e perda de bits em `coils` (ex.: `remote_emergency` perdido se `set_telemetry` atualizar `bit 0` concorrentemente). |
| **A-04** | `main/hal/pcnt.c:88-97` | **Condição de corrida em `pcnt_get_count`:** `pcnt_unit_get_count()` é chamado **fora** da seção crítica `spinlock`, antes de ler `accumulated_overflows`. | Se `pcnt_on_reach_isr` disparar entre as linhas 89 e 93, o retorno somará `hw_count ≈ 30000` com `overflow` já incrementado, gerando um pico espúrio de `±30000` pulsos (`±1272 mm`) por 1 ciclo. |

### 3.2 Média Prioridade

| # | Local | Descrição | Impacto |
| :-: | :--- | :--- | :--- |
| **A-05** | `README.md`, `Kconfig.projbuild`, `sdkconfig`, `start_supervisory.sh`, `tools/supervisory/ui_main.py`, `modbus_worker.py` | **Divergência RTU vs TCP:** `sdkconfig` ativa `WIZ_TCP`, `modbus_worker.py` implementa **apenas** `ModbusTcpClient`, e a barra superior de `ui_main.py` exibe IP/Porta. Porém `Kconfig.projbuild` tem `RTU` como padrão, `README.md` e `start_supervisory.sh` instruem conexão via `/dev/ttyACM0`, e `ui_main.py:407,437` + `main.py:3` exibem títulos/logs de Modbus RTU. | Confusão operacional e falha ao conectar caso alguém compile com um `sdkconfig` novo (que cairá em RTU, incompatível com o SCADA TCP atual). |
| **A-06** | `main/maquina/guia_linear.c:15-16, 53-54` | **Escrita de telemetria fora do spinlock:** `current_pos_mm`, `current_vel_mm_s` (e `motor.current_effort`) são escritos no Core 1 sem `self->lock`, embora lidos no Core 0 sob `self->lock`. | Leitura potencialmente inconsistente entre os três campos (embora `float` de 32 bits alinhado seja atômico no Xtensa). |
| **A-07** | `main/drivers/display.c:42-115` | **Bloqueio do Core 0 via `delay_us`:** `lcd_hw_handshake` faz > 24 ms de *busy-wait* (`esp_rom_delay_us`) a cada 2 s se o LCD estiver desconectado; `write_lines` envia 34 bytes (68 nibbles × 3 transações I2C) a `50 kHz` a cada `500 ms` (várias dezenas de ms). Além disso, `line1_cache`/`line2_cache` são preenchidos mas nunca comparados para pular escritas iguais. | Degrada a latência de resposta do Modbus RTU (no modo RTU) e aumenta o tempo de resposta da `AppSupervision` no Core 0. |
| **A-08** | `main/drivers/motor.c:54` | **`delay_us(100)` na reversão:** *Busy-wait* de `100 µs` (10% do período de `1 ms`) dentro de `GuiaControl1kHz` ao inverter o sentido do motor. | Consome margem temporal do Core 1; se o PID oscilar em torno de zero, reduz a folga de CPU. |
| **A-09** | `main/maquina/guia_linear.c:72-75` | **Derivada não atualizada dentro da banda morta:** Quando `error_db == 0.0f`, `st_pid_d_deriv` e `st_pid_d_ema` não são atualizados nem resetados. | Se o carro derivar dentro da banda morta e sair após algum tempo, o termo derivativo calculará `(pos_atual - pos_antiga) / 0.001 s` (pequeno *kick*). |
| **A-10** | `main/drivers/modbus_rtu.c:57, 75` | **Checagem de limites em FC `0x01` e `0x02`:** Permite `(start_addr + quantity) <= 16`, mas preenche apenas 1 byte (`resp[3]`, `resp_len = 4`) mesmo quando `resp[2] = (quantity + 7) / 8` vale `2`. | Se um mestre solicitar `9..16` coils/discretes, receberá um frame RTU malformado (1 byte a menos que o `byte_count` declarado). |
| **A-11** | `main/app/app_controller.c:99, 116` | **Notificação da ISR de emergência:** `app_emergency_isr` chama `vTaskNotifyGiveFromISR`, mas `app_control_task_core1` dorme em `vTaskDelayUntil` (que não é acordado por notificações) e apenas drena a notificação com timeout `0`. | Sem perda funcional grave (o debounce já exige 10 ticks de 1 ms), mas a ISR não antecipa o despertar da task. |
| **A-12** | `main/drivers/wiz_eth.c:83` | **MAC address hardcoded:** `{0x02, 0x00, 0x00, 0x12, 0x34, 0x56}`. | Conflito de endereço MAC se dois controladores forem ligados na mesma rede Ethernet. |

### 3.3 Baixa Prioridade / Melhorias

| # | Local | Descrição |
| :-: | :--- | :--- |
| **A-13** | `main/app/main.c` e `app_controller.c` | Valores de retorno (`esp_err_t`) de `wiz_eth.init`, `modbus->init`, `guia.init`, etc. são ignorados (não há log ou sinalização de falha de boot). |
| **A-14** | `main/app/app_controller.c:128-130` | Se `self->modbus == NULL` (ou `poll` retornar imediatamente sob flood serial), `AppSupervision` não tem `vTaskDelay` de fallback e pode acionar o TWDT (`IDLE0`). |
| **A-15** | `tools/supervisory/ui_main.py` | Os spinboxes `kp`/`ki`/`kd` não são sincronizados com os valores lidos na telemetria; além disso, `ui_main.py` lê `_connected` e `_user_wants_connected` diretamente da `QThread` sem lock. |
| **A-16** | `tools/supervisory/modbus_worker.py` | Usa o argumento `slave=self.slave_id` (em `pymodbus >= 3.10`, o parâmetro foi renomeado para `device_id=`). |
| **A-17** | `sdkconfig` | CPU configurada em `160 MHz` (em vez de `240 MHz`) e otimização em modo Debug (`-Og`). |
| **A-18** | `main/drivers/modbus_regs.c` | `kp`, `ki`, `kd` padrão (`2.0`, `0.5`, `0.05`) estão duplicados em `guia_linear.c`, `modbus_regs.c`, `modbus_worker.py` e `ui_main.py` (sem constante única compartilhada). |
