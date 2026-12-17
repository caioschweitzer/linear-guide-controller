# 05 — Engenharia de Controle, Cinemática e Máquina de Estados

## 1. Cinemática e Aquisição de Realimentação

A leitura de posição e velocidade é executada no início de cada chamada de `guia_step_impl(self, dt)` com `dt = 0.001 s` (`1000 Hz`):

1. **Contagem de pulsos em quadratura 4×:**
   $$N[k] = (\text{overflows} \times 30000 + N_{\text{hw}} - N_{\text{offset}}) \cdot s_{\text{dir}}$$
   onde $s_{\text{dir}} = +1$ (configurado em `guia_linear_create`).

2. **Posição linear (mm):**
   $$x[k] = N[k] \cdot K_{\text{mm}}, \qquad K_{\text{mm}} = \frac{P}{N_{\text{rev}}} = \frac{42{,}4115\;\text{mm/rev}}{1000\;\text{pulsos/rev}} = 0{,}0424115\;\text{mm/pulso}$$
   - Resolução: `~23,5785 pulsos/mm` (encoder equivalente a `250 PPR` em quadratura 4× = `1000 pulsos/rev`).
   - Curso máximo útil: `670,0 mm` (`~15.798 pulsos`).
   - `guia_linear_t::step(self, dt)` é agnóstico à frequência de amostragem, recebendo `dt = 0.001 s` do Core 1.

3. **Velocidade bruta (derivada *backward*):**
   $$v_{\text{raw}}[k] = \frac{x[k] - x[k-1]}{\Delta t}$$
   *(Na primeira iteração após reset ou se $\Delta t \le 0{,}0001\;\text{s}$, retorna `0.0`.)*

4. **Velocidade filtrada (EMA — *Exponential Moving Average*):**
   $$v[k] = \alpha_v \cdot v_{\text{raw}}[k] + (1 - \alpha_v) \cdot v[k-1], \qquad \alpha_v = 0{,}2$$
   Com $\Delta t = 1\;\text{ms}$ e $\alpha_v = 0{,}2$, a constante de tempo equivalente é $\tau_v \approx \frac{1-\alpha_v}{\alpha_v}\Delta t = 4\;\text{ms}$ (frequência de corte $f_c \approx \frac{\alpha_v}{2\pi \Delta t} \approx 31{,}8\;\text{Hz}$).

---

## 2. Diagrama de Blocos da Malha Fechada (PID)

Implementado "fio-a-fio" em `main/maquina/guia_linear.c` usando `main/blocos/control_blocks.c`:

```mermaid
flowchart LR
    SP["Setpoint (mm)"] --> CLAMP["Clamp<br/>[0, 670]"]
    CLAMP --> SUM1(("+"))
    POS["Posição x[k]<br/>(mm)"] -->|"-1"| SUM1
    SUM1 -->|"e[k]"| DB["Deadband<br/>±0.05 mm"]

    DB -->|"e_db[k]"| KP["Ganho Kp"]
    DB -->|"e_db[k]"| KI["Integrador AW<br/>Ki, [-100, 100]"]

    POS -->|"-x[k]"| DERIV["Derivada<br/>d(-x)/dt"]
    DERIV --> EMA["Filtro EMA<br/>α_d = 0.15"]
    EMA --> KD["Ganho Kd"]

    KP -->|"u_P"| SUM3(("+"))
    KI -->|"u_I"| SUM3
    KD -->|"u_D"| SUM3

    SUM3 -->|"u_pid"| SAT["Saturação<br/>[-100, +100] %"]
    SAT -->|"is_saturated"| KI
    SAT -->|"effort (%)"| SERVO["ServoMotor<br/>(Ponte H + Motor)"]
```

### 2.1 Equações Matemáticas de Cada Bloco

Todos os blocos em `control_blocks.c` verificam `!isnan(v) && !isinf(v)` antes de operar; qualquer entrada inválida retorna `0.0f` (em `blk_saturation`, também limpa `out_is_saturated = false`).

| Bloco | Função C | Equação / Regra |
| :--- | :--- | :--- |
| **Clamp de setpoint** | `blk_clamp(sp, 0, 670)` | $r[k] = \min(\max(sp, 0), 670)$ |
| **Erro** | `blk_sum(r, -x)` | $e[k] = r[k] - x[k]$ |
| **Banda morta** | `blk_deadband(e, 0.05)` | $e_{\text{db}}[k] = \begin{cases} 0, & |e[k]| \le 0{,}05 \\ e[k], & |e[k]| > 0{,}05 \end{cases}$ |
| **Comportamento na banda morta** | `guia_linear.c:72-75` | Se $e_{\text{db}}[k] = 0$: zera integrador, `is_saturated = false`, aplica `effort = 0.0%` (não atualiza `st_pid_d_deriv`). |
| **Termo Proporcional** | `blk_gain(e_db, kp)` | $u_P[k] = K_p \cdot e_{\text{db}}[k]$ |
| **Termo Integral (Anti-Windup)** | `blk_integrator_aw(...)` | Se $K_i = 0 \Rightarrow u_I = 0$. Se não saturado e $\Delta t > 0{,}0001$: $u_I[k] = \text{clamp}(u_I[k-1] + K_i \cdot e_{\text{db}}[k] \cdot \Delta t, -100, 100)$. Se saturado, **congela** $u_I[k] = u_I[k-1]$. |
| **Derivada na Medição** | `blk_derivative(..., -x, dt)` | $d[k] = \frac{-x[k] - (-x[k-1])}{\Delta t} = -\frac{x[k] - x[k-1]}{\Delta t}$ *(evita derivative kick em degraus de setpoint)*. |
| **Filtro EMA na Derivada** | `blk_lowpass_ema(..., d, 0.15)` | $d_f[k] = \alpha_d \cdot d[k] + (1 - \alpha_d) \cdot d_f[k-1]$, com $\alpha_d = 0{,}15$ ($f_c \approx 23{,}9\;\text{Hz}$). Se $\alpha \le 0$ ou $\alpha > 1$, usa fallback `0.2`. |
| **Termo Derivativo** | `blk_gain(d_f, kd)` | $u_D[k] = K_d \cdot d_f[k]$ |
| **Soma e Saturação** | `blk_sum3` + `blk_saturation` | $u[k] = \text{clamp}(u_P + u_I + u_D, -100, 100)$; `is_saturated = true` se ultrapassou os limites. |

### 2.2 Parâmetros Padrão de Controle

| Parâmetro | Valor Padrão | Onde é Definido | Alterável Online? |
| :--- | :--- | :--- | :-: |
| `max_travel_mm` | `670.0 mm` | `guia_linear.h` | Não |
| `mm_per_pulse` | `0.0424115 mm/pulso` | `guia_linear.h` | Não |
| `kp` | `2.0` | `guia_linear.c` / `modbus_regs.c` | Sim (Modbus `0x0003..0x0004`) |
| `ki` | `0.5` | `guia_linear.c` / `modbus_regs.c` | Sim (Modbus `0x0005..0x0006`) |
| `kd` | `0.05` | `guia_linear.c` / `modbus_regs.c` | Sim (Modbus `0x0007..0x0008`) |
| `deadband_mm` | `0.05 mm` | `guia_linear.c` | Não |
| `alpha_vel` | `0.2` | `guia_linear.c` | Não |
| `alpha_d` | `0.15` | `guia_linear.c` | Não |
| `BLK_MIN_DT_S` | `0.0001 s` | `control_blocks.h` | Não |
| Esforço de *homing* | `-60.0 %` | `guia_linear.c` | Não |

---

## 3. Acionamento da Ponte H e Reversão Segura

Em `motor_set_effort_impl` (`main/drivers/motor.c`):

| `effort_pct` | `target_dir` | `PWM` | `IN1` (GPIO 5) | `IN2` (GPIO 6) | Modo |
| :--- | :-: | :--- | :-: | :-: | :--- |
| `> 0` (até `+100`) | `+1` | `effort_pct` % | `HIGH` | `LOW` | Avanço |
| `< 0` (até `-100`) | `-1` | `|effort_pct|` % | `LOW` | `HIGH` | Recuo |
| `== 0` ou `brake()` | `0` | `0` % | `LOW` | `LOW` | Parado / freio passivo |
| `NaN` ou `Inf` | `0` | `0` % | `LOW` | `LOW` | Freio de segurança |

- **Tempo morto de reversão:** Quando `last_direction` muda diretamente de `+1` para `-1` (ou `-1` para `+1`), o driver executa `motor_brake_impl()` e aguarda **`100 µs`** (`delay_us(100)`) antes de energizar o sentido inverso.

---

## 4. Máquina de Estados Finitos (FSM)

O sistema possui duas enumerações espelhadas — `app_state_t` (Camada 4) e `guia_mode_t` (Camada 3):

| Código | `app_state_t` | `guia_mode_t` | Ação no Motor | PID | LED Status | Texto LCD |
| :-: | :--- | :--- | :--- | :--- | :--- | :--- |
| **0** | `APP_STATE_IDLE` | `GUIA_MODE_IDLE` | `effort = 0.0%` | Resetado | Aceso contínuo | `IDLE  ` |
| **1** | `APP_STATE_MOVING` | `GUIA_MODE_CLOSED_LOOP` | PID `[-100, +100]%` | Ativo | Pisca `1 Hz` (500 ms) | `MOVING` |
| **2** | `APP_STATE_EMERGENCY` | `GUIA_MODE_EMERGENCY` | `brake()` (`0%`) | Resetado | Pisca `5 Hz` (100 ms) | `EMERG ` |
| **3** | `APP_STATE_HOMING` | `GUIA_MODE_HOMING` | `-60.0%` até *home* | Resetado | Pisca `2 Hz` (250 ms) | `HOMING` |

```mermaid
stateDiagram-v2
    [*] --> IDLE : Boot

    IDLE --> MOVING : Start físico / CMD_START (1) / Coil 2
    IDLE --> HOMING : CMD_HOME (4)

    MOVING --> IDLE : Start físico / CMD_STOP (2) / CMD_RESET (3)
    MOVING --> HOMING : CMD_HOME (4)

    HOMING --> IDLE : Sensor home acionado (autônomo) / CMD_STOP / CMD_RESET
    HOMING --> MOVING : CMD_START (1) / Coil 2

    IDLE --> EMERGENCY : E-Stop físico (10 ms) / CMD 99 / Coil 1
    MOVING --> EMERGENCY : E-Stop físico (10 ms) / CMD 99 / Coil 1
    HOMING --> EMERGENCY : E-Stop físico (10 ms) / CMD 99 / Coil 1

    EMERGENCY --> IDLE : CMD_STOP (2) ou CMD_RESET (3)<br/>[SOMENTE se E-Stop físico liberado]
```

### Regras Críticas de Transição (`app_request_state_impl`)
1. **Prioridade absoluta da emergência:** Se `new_state == APP_STATE_EMERGENCY` **ou** `btn_emergency.is_pressed()` for verdadeiro, o estado é forçado para `APP_STATE_EMERGENCY` e `guia.emergency_stop()` é chamado.
2. **Travamento (*latch*):** Estando em `APP_STATE_EMERGENCY`, qualquer pedido de transição diferente de `APP_STATE_IDLE` é **rejeitado** (`return false`). O botão físico Start também **não** limpa a emergência (ele só alterna `IDLE <-> MOVING`).
3. **Rotina autônoma de *homing*:**
   - Enquanto `sensor_home` estiver `false`, o Core 1 aplica `-60.0%`.
   - Assim que `sensor_home` fica `true`, o Core 1 executa: `servo.brake()` → `servo.zero_encoder()` → `guia_reset_kinematics_blocks()` → sob lock, define `mode = GUIA_MODE_IDLE` e `routine_finished = true`.
   - Na iteração seguinte do Core 0, `AppSupervision` lê `tel.routine_finished == true` com `state == APP_STATE_HOMING` e sincroniza `atomic_store(&self->state, APP_STATE_IDLE)`.
