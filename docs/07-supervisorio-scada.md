# 07 — Aplicação Supervisória (SCADA Desktop)

A estação de supervisão está localizada em `tools/supervisory/` e foi construída em **Python 3** com **PyQt6**, **PyQtGraph** e **pymodbus**.

> **Nota importante:** Na versão atual do código, a comunicação implementada em `modbus_worker.py` e na barra superior de `ui_main.py` é **Modbus TCP** (`192.168.1.100:502`), embora o título da janela, a mensagem inicial de log, `README.md` e `start_supervisory.sh` ainda contenham referências textuais a Modbus RTU/USB (detalhado em [Doc 08](08-operacao-build-e-auditoria-tecnica.md)).

---

## 1. Dependências (`tools/requirements_supervisory.txt`)

- `PyQt6>=6.5.0` — Interface gráfica e `QThread` / sinais e slots.
- `pyqtgraph>=0.13.0` — Gráficos científicos acelerados em tempo real.
- `pymodbus>=3.5.0` — Cliente Modbus TCP (`ModbusTcpClient`).
- `pyserial>=3.5` — Listado para suporte serial (não importado na versão TCP atual).
- `pytest>=7.0.0` — Ferramenta de testes (sem arquivos de teste no repositório atual).

---

## 2. Arquitetura Multi-Thread

```mermaid
flowchart LR
    subgraph GUI["Main Thread (PyQt6 Event Loop)"]
        WIN["SupervisoryMainWindow"]
        CARDS["5x DigitalDisplayCard"]
        PLOTS["3x PyQtGraph Plots<br/>(deques circulares)"]
        CTRLS["Botões / SpinBoxes / Slider"]
    end

    subgraph WORKER["Worker Thread (QThread)"]
        MW["ModbusWorker"]
        Q["queue.Queue<br/>(FIFO de comandos)"]
        CLI["ModbusTcpClient<br/>(timeout=1s, retries=1)"]
    end

    CTRLS -->|"queue_*()"| Q
    Q --> MW
    MW <--> CLI
    CLI <-->|"TCP :502"| ESP["ESP32-S3<br/>192.168.1.100"]
    MW -->|"telemetry_updated (dict)"| WIN
    MW -->|"connection_status_changed"| WIN
    MW -->|"log_message (str)"| WIN
    WIN --> CARDS
    WIN --> PLOTS
```

### 2.1 `ModbusWorker` (`tools/supervisory/modbus_worker.py`)
- **Parâmetros padrão:** `host = "192.168.1.100"`, `port = 502`, `slave_id = 1`, `poll_interval_sec = 0.01` (`100 Hz`), `reconnect_interval_sec = 2.0`.
- **Fila de comandos (`_command_queue`):** Desacopla cliques da UI das chamadas bloqueantes de socket:
  - `CONNECT`, `DISCONNECT`
  - `WRITE_SETPOINT` → `write_registers(0x0000, [hi, lo])`
  - `WRITE_COMMAND` → `write_register(0x0002, cmd_code)`
  - `WRITE_EMERGENCY` → escreve `command = 99` **e** `coil 1 = True` (redundância)
  - `WRITE_PID` → `write_registers(0x0003, [kp_hi, kp_lo, ki_hi, ki_lo, kd_hi, kd_lo])`
- **Ciclo de polling (`_poll_telemetry`):**
  - **A cada ciclo (`~100 Hz`):**
    1. `read_input_registers(0x0000, count=7)` → `pos`, `vel`, `duty`, `state`.
    2. `read_holding_registers(0x0000, count=9)` → `setpoint`, `kp`, `ki`, `kd`.
  - **A cada 5 ciclos (`~20 Hz`):**
    3. `read_discrete_inputs(0x0000, count=4)` → `estop_button`, `start_button`, `safety_enable`, `home_sensor`.
    4. `read_coils(0x0000, count=1)` → `led_status`.
- **Reconexão automática:** Se `_user_wants_connected == True` e o socket cair, `_handle_disconnect` fecha o cliente e o loop tenta reconectar a cada `2.0 s`.
- **Encerramento:** `stop_thread()` define `_running = False`, enfileira `DISCONNECT` e aguarda até `1000 ms` (`self.wait(1000)`).

---

## 3. Interface Gráfica (`tools/supervisory/ui_main.py`)

Janela `SupervisoryMainWindow` (`1280×800`) dividida em 3 faixas verticais:

1. **Barra Superior (Conexão e Status):**
   - Campos `IP Addr` (`192.168.1.100`), `Port` (`502`), `Slave ID` (`1`).
   - Botão `CONNECT` / `DISCONNECT`.
   - Botão de alternância de tema (`☀️ Modo Claro` / `🌙 Modo Escuro`) — paletas inspiradas em Catppuccin Mocha (Dark) e Latte (Light).
   - Dois `StatusBadge`: estado da conexão e estado da máquina (`IDLE`, `MOVING`, `EMERGENCY`, `HOMING`).

2. **Área Central (Split horizontal 2:3):**
   - **Esquerda — Controles:**
     - *Motion Control & Commands:* `QDoubleSpinBox` (`0.00–670.00 mm`) sincronizado com `QSlider` (`0–6700`, passo `0.1 mm`), botões `START MOTION` (envia setpoint antes do comando `1`), `STOP (2)`, `FIND HOME (4)`, `RESET FAULT (3)` e botão destacado `EMERGENCY STOP`.
     - *PID Closed-Loop Gain Tuning:* `Kp`, `Ki`, `Kd` com **6 casas decimais** (faixa `0.0` a `1.000.000.0`, padrões `2.0`, `0.5`, `0.05`) e botão `APPLY PID GAINS`.
     - *Hardware Safety & Signals Status:* Rótulos coloridos para E-Stop, Start, Home Sensor, Safety Enable, Motor Duty e Status LED.
   - **Direita — Telemetria:**
     - **5 `DigitalDisplayCard`:** Posição Atual (`mm`), Setpoint Alvo (`mm`), Erro `SP - PV` (`mm`, fica verde quando `|erro| <= 0.1 mm`), Velocidade (`mm/s`) e Esforço PWM (`%`).
     - **Barra do gráfico:** `QSpinBox` do tamanho do buffer FIFO (`50–3000 pts`, padrão `300 pts` = `~3 s` a `100 Hz`), botão `Limpar Gráficos` e contador `Pontos exibidos`.
     - **3 gráficos PyQtGraph empilhados:**
       1. *Position Tracking (mm):* Setpoint (tracejado) vs Posição Atual.
       2. *Velocity Telemetry (mm/s).*
       3. *Calculated Motor Duty Cycle (%).*

3. **Rodapé — Console de Log:**
   - `QTextEdit` somente leitura (`maxHeight = 120 px`) com carimbo de hora `[HH:MM:SS]` para eventos de conexão, comandos enviados, trocas de tema e erros.

---

## 4. Script de Inicialização (`start_supervisory.sh`)

O script bash na raiz do projeto executa automaticamente:
1. Define `PYTHONPATH` apontando para a raiz do repositório.
2. Detecta o interpretador Python nesta ordem: `.venv/bin/python` → `tests/.venv/bin/python` → `python3`/`python` do sistema.
3. Limpa variáveis de ambiente de pacotes Snap (`LOCPATH`, `GTK_PATH`, `GTK_EXE_PREFIX`, `GTK_IM_MODULE_FILE`) que costumam causar falha no Qt quando executado do terminal integrado do VS Code Snap.
4. Recupera `XAUTHORITY` em sessões GNOME/Wayland (`.mutter-Xwaylandauth.*` ou `~/.Xauthority`) e configura `QT_QPA_PLATFORM="wayland;xcb"`.
5. Lista portas `/dev/ttyUSB*` e `/dev/ttyACM*` verificando permissões de leitura/escrita (legado do modo RTU).
6. Executa `python -m tools.supervisory.main "$@"`.
