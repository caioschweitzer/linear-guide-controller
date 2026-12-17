# 01 — Definição do Problema e Requisitos

## 1. Contextualização e Declaração do Problema

Sistemas de movimentação linear de um eixo — presentes em bancadas didáticas de automação, máquinas CNC simplificadas, mesas de posicionamento, manipuladores pick-and-place e equipamentos de inspeção — exigem que um carro móvel seja conduzido com precisão e repetibilidade até uma posição alvo (*setpoint*) ao longo de um curso mecânico limitado, respeitando restrições de segurança operacional e permitindo supervisão remota.

O problema central resolvido por este projeto consiste em **projetar e implementar um controlador embarcado determinístico, modular e seguro para uma guia linear motorizada de 670 mm**, capaz de:

1. **Estimar posição e velocidade em tempo real** a partir de um encoder incremental em quadratura, mantendo precisão mesmo com ruído elétrico (EMI) e sem perda de contagem por estouro de registrador de 16 bits.
2. **Estabelecer referência absoluta de origem (*homing*)** de forma autônoma, uma vez que encoders incrementais perdem a referência física após desligamento ou reinicialização.
3. **Controlar a posição em malha fechada (PID)** com taxa determinística de 1 kHz, mitigando efeitos clássicos de controle digital como *derivative kick*, ruído na derivada, *integral windup* em saturação do atuador e *chattering* próximo ao setpoint.
4. **Acionar com segurança o motor DC via ponte H**, evitando curto-circuito de braço (*shoot-through*) durante reversões bruscas de sentido e protegendo contra valores numéricos inválidos (`NaN`/`Inf`).
5. **Reagir de forma confiável a eventos de emergência**, tanto físicos (botão cogumelo/E-Stop em painel) quanto remotos (via supervisório), rejeitando transientes eletromagnéticos espúrios sem comprometer a parada segura.
6. **Operar tanto localmente quanto remotamente**, oferecendo interface homem-máquina (IHM) local (botão Start, LED de status, display LCD 16×2 I2C) e comunicação industrial **Modbus** intercambiável (RTU via USB ou TCP via Ethernet) para um supervisório SCADA desktop.
7. **Isolar o laço de controle em tempo real** de tarefas lentas ou bloqueantes (I2C do LCD, pilha TCP/IP, parsing Modbus, interface com usuário), evitando jitter ou perda de estabilidade.

---

## 2. Objetivos do Sistema

| Tipo | Objetivo |
| :--- | :--- |
| **Controle** | Executar malha fechada PID de posição a `1000 Hz` (`dt = 1 ms`) com ajuste online dos ganhos `Kp`, `Ki` e `Kd`. |
| **Referenciamento** | Permitir rotina de *homing* autônoma até o sensor de fim de curso, zerando o encoder e retornando automaticamente a `IDLE`. |
| **Segurança** | Garantir parada imediata em estado `EMERGENCY` com travamento (*latch*), exigindo reset explícito para `IDLE` somente após liberação do botão físico. |
| **Supervisão** | Expor telemetria (posição, velocidade, duty cycle, estado da máquina e I/Os digitais) e aceitar comandos/setpoints via protocolo Modbus padrão. |
| **Manutenibilidade** | Adotar arquitetura limpa em camadas (C orientado a objetos sem alocação dinâmica) com desacoplamento do meio físico de comunicação. |
| **Usabilidade** | Fornecer supervisório gráfico em Python/PyQt6 com gráficos em tempo real, cartões digitais, temas claro/escuro e reconexão automática. |

---

## 3. Escopo do Sistema

### 3.1 Dentro do Escopo (Implementado no `master`)
- Controle de posição em malha fechada (PID com *deadband*, anti-windup, derivada na medição e filtro EMA).
- Rotina autônoma de *homing* em direção negativa (`-60%` PWM) até acionamento do sensor *home*.
- Máquina de estados finitos com 4 estados: `IDLE`, `MOVING`, `EMERGENCY` e `HOMING`.
- Operação local via botão Start (com *toggle* `IDLE <-> MOVING`), botão de emergência, LED de status e LCD 16×2 I2C (com reconexão automática).
- Comunicação Modbus Slave com seleção em compilação (Kconfig):
  - **Modbus RTU** sobre USB Serial JTAG nativo (implementação própria em `modbus_rtu.c`).
  - **Modbus TCP** sobre Ethernet WIZ550io/W5500 via SPI2 (via `espressif/esp-modbus`).
- Aplicativo supervisório desktop em Python/PyQt6 (`tools/supervisory/`).
- Alocação estática de toda a hierarquia de objetos do firmware (sem `malloc`/`free` no código da aplicação).

### 3.2 Fora do Escopo (Versão Atual `master`)
- Geração nativa de trajetórias senoidais e rajadas de malha aberta (*open-loop burst*) — removidos deliberadamente no commit `bf45f0f` para manter `master` como controlador básico.
- Persistência em memória não volátil (NVS/EEPROM) de ganhos PID, configuração de rede ou posição.
- Controle de múltiplos eixos sincronizados ou interpolação de trajetória (ex.: perfil trapezoidal/S-curve).
- Sensor de fim de curso positivo (limite superior é apenas por software via *clamp* em `670.0 mm`).
- Exportação de curvas para CSV/imagem no supervisório e suíte automatizada de testes (removidos no commit `e69b0cc`).
- Autenticação, criptografia (TLS) ou controle de acesso no protocolo Modbus.

---

## 4. Requisitos Funcionais (RF)

| ID | Descrição | Componente Responsável |
| :--- | :--- | :--- |
| **RF-01** | O sistema deve ler a posição da guia linear em quadratura 4× e convertê-la para milímetros usando o fator `0.0424115 mm/pulso`. | `pcnt_t`, `encoder_t`, `guia_linear_t` |
| **RF-02** | O sistema deve estimar a velocidade linear (mm/s) pela derivada discreta da posição seguida de filtro passa-baixa EMA (`alpha = 0.2`). | `control_blocks`, `guia_linear_t` |
| **RF-03** | O sistema deve limitar (*clamp*) o setpoint de posição ao intervalo físico `[0.0, 670.0] mm`. | `guia_linear_t` |
| **RF-04** | No estado `MOVING` (`GUIA_MODE_CLOSED_LOOP`), o sistema deve calcular o esforço do motor em `[-100%, +100%]` via PID digital e aplicá-lo à ponte H. | `guia_linear_t`, `servo_motor_t`, `motor_t` |
| **RF-05** | O sistema deve aplicar banda morta (*deadband*) de `0.05 mm` sobre o erro de posição, zerando o integrador e o esforço quando `|erro| <= 0.05 mm`. | `control_blocks`, `guia_linear_t` |
| **RF-06** | No estado `HOMING`, o sistema deve mover o carro em direção negativa (`-60.0%` de esforço) até detectar o sensor *home* (GPIO 37, ativo em alto). | `guia_linear_t` |
| **RF-07** | Ao detectar o sensor *home* durante `HOMING`, o sistema deve frear o motor, zerar o encoder, resetar blocos cinemáticos, sinalizar conclusão (`routine_finished = true`) e transitar para `IDLE`. | `guia_linear_t`, `app_controller_t` |
| **RF-08** | O sistema deve suportar os comandos Modbus: `START (1)`, `STOP (2)`, `RESET (3)`, `HOME (4)` e `SIMULATE_EMERGENCY (99)`, com limpeza automática (*auto-clear*) após consumo. | `modbus_regs`, `app_controller_t` |
| **RF-09** | O sistema deve suportar acionamento remoto via *coils* Modbus: `Coil 1` (emergência remota) e `Coil 2` (start remoto), ambos com *auto-clear* após leitura. | `modbus_regs`, `app_controller_t` |
| **RF-10** | O sistema deve permitir leitura e atualização em tempo real dos ganhos `Kp`, `Ki` e `Kd` via Holding Registers Modbus, rejeitando valores negativos, `NaN` ou `Inf`. | `modbus_regs`, `app_controller_t`, `guia_linear_t` |
| **RF-11** | O sistema deve publicar continuamente a telemetria nos Input Registers (posição, velocidade, duty cycle, estado), Discrete Inputs (botões e sensor home) e Coil 0 (estado do LED). | `modbus_regs`, `app_controller_t` |
| **RF-12** | O botão físico Start (GPIO 11) deve possuir debounce de `50 ms` e alternar entre `IDLE` e `MOVING` a cada pressionamento (borda de subida estável). | `app_controller_t`, `botao_t` |
| **RF-13** | O LED de status (GPIO 7) deve indicar visualmente o estado da FSM: aceso contínuo (`IDLE`), `1 Hz` (`MOVING`), `2 Hz` (`HOMING`) e `5 Hz` (`EMERGENCY`). | `app_controller_t`, `led_t` |
| **RF-14** | O display LCD 16×2 I2C deve exibir posição, velocidade e estado abreviado, atualizado a `2 Hz` (`500 ms`), com tentativa de reconexão automática a cada `2 s` em caso de falha I2C. | `app_controller_t`, `display_t` |
| **RF-15** | O transporte Modbus (RTU ou TCP) deve ser selecionável em tempo de compilação via `menuconfig` sem alterar o código de `app_controller_t`. | `Kconfig.projbuild`, `main.c`, `modbus_if_t` |
| **RF-16** | O supervisório deve exibir cartões numéricos (posição, setpoint, erro, velocidade, esforço), 3 gráficos em tempo real, indicadores de I/O, log de eventos e controles de operação/PID. | `SupervisoryMainWindow` |

---

## 5. Requisitos Não Funcionais (RNF)

| ID | Categoria | Descrição |
| :--- | :--- | :--- |
| **RNF-01** | **Tempo Real** | A malha de controle deve executar no **Core 1** com período nominal de `1 ms` (`1000 Hz`), prioridade `10`, utilizando `vTaskDelayUntil`. |
| **RNF-02** | **Isolamento** | Tarefas de supervisão, IHM e Modbus devem executar no **Core 0** (prioridade `5`), isoladas da malha de controle. |
| **RNF-03** | **Memória** | Nenhum objeto do firmware (`main/`) deve depender de alocação dinâmica (`malloc`/`calloc`/`free`) em tempo de execução; todas as instâncias são estáticas ou embutidas por composição. |
| **RNF-04** | **Portabilidade/Modularity** | O firmware deve seguir estritamente a separação em 4 camadas (HAL, Drivers, Máquina, Aplicação) + biblioteca funcional de Blocos de Controle. |
| **RNF-05** | **Robustez Numérica** | Todos os blocos de controle e o driver de motor devem validar entradas contra `NaN` e `Inf`, retornando `0.0f` ou freando o motor em caso de anomalia. |
| **RNF-06** | **Imunidade a Ruído** | O encoder deve usar filtro de glitch em hardware de `1000 ns`; o botão de emergência deve combinar filtro de glitch em hardware (`gpio_pin_glitch_filter`) com debounce contínuo de `10 ms` no Core 1. |
| **RNF-07** | **Interoperabilidade** | Valores `float` no Modbus devem seguir IEEE 754 32 bits em ordem Big-Endian de palavras (MSW no registrador de menor endereço, LSW no seguinte — padrão *ABCD*). |
| **RNF-08** | **Responsividade UI** | Toda comunicação Modbus do supervisório deve rodar em uma `QThread` dedicada (`ModbusWorker`) para não travar o loop de eventos do PyQt6. |
| **RNF-09** | **Confiabilidade de Enlace** | O supervisório deve reconectar automaticamente a cada `2.0 s` em caso de queda de conexão enquanto o operador mantiver a sessão ativa. |

---

## 6. Requisitos de Segurança

| ID | Requisito de Segurança | Status no Código |
| :--- | :--- | :--- |
| **SEG-01** | **Parada de Emergência por Hardware:** Acionamento contínuo por `10 ms` em nível alto no GPIO 12 deve forçar `APP_STATE_EMERGENCY` e frear o motor imediatamente no Core 1. | Implementado |
| **SEG-02** | **Travamento (*Latch*) de Emergência:** Uma vez em `EMERGENCY`, o sistema só pode sair mediante comando explícito para `IDLE` (`STOP`/`RESET`) **e** somente se o botão físico de emergência estiver liberado. | Implementado |
| **SEG-03** | **Reset do PID em Falha/Parada:** Ao entrar em `EMERGENCY`, `IDLE` ou `HOMING`, o acumulador integral e os estados da derivada devem ser zerados para evitar saltos ao retomar `MOVING`. | Implementado |
| **SEG-04** | **Proteção de Reversão da Ponte H:** Ao inverter o sentido de rotação (`+1 <-> -1`), o driver deve aplicar freio passivo (`PWM = 0`, `IN1 = IN2 = 0`) por `100 µs` antes de energizar o sentido oposto. | Implementado |
| **SEG-05** | **Habilitação de Segurança (*Safety Enable*):** Leitura do pino GPIO 13 como intertravamento de segurança. | **Parcial** — lido e publicado via Modbus, porém **não bloqueia** o acionamento no firmware (ver [Doc 08](08-operacao-build-e-auditoria-tecnica.md)). |
| **SEG-06** | **Limites de Curso:** Limite inferior por sensor *home* (NF ligado ao GND com pull-up interno — fio partido ativa nível alto, *fail-safe* parcial); limite superior por *clamp* de software em `670.0 mm`. | Implementado (sem chave física superior) |

---

## 7. Restrições Físicas e de Plataforma

- **Curso mecânico útil:** `0.0 mm` a `670.0 mm` (`GUIA_MAX_TRAVEL_MM`).
- **Resolução linear:** `0.0424115 mm/pulso` (`GUIA_MM_PER_PULSE`), equivalente a aproximadamente **23,58 pulsos/mm** e **15.798 pulsos** ao longo de todo o curso útil.
- **Tensão lógica:** `3,3 V` (GPIOs do ESP32-S3; não tolerantes a `5 V`).
- **Relógio do FreeRTOS:** `CONFIG_FREERTOS_HZ = 1000` (obrigatório para que `pdMS_TO_TICKS(1)` resulte em `1` tick em vez de `0`).
- **Frequência da CPU:** `160 MHz` configurada em `sdkconfig` (hardware suporta até `240 MHz`).
- **Rede Ethernet (modo TCP):** IPv4 estático (DHCP cliente desabilitado explicitamente em `wiz_eth.c`), padrão `192.168.1.100/24`, gateway `192.168.1.1`, porta TCP `502`.

---

## 8. Dimensões Mecânicas e Layout Físico da Bancada

*(Dados físicos registrados na documentação original do projeto.)*

### 8.1 Parâmetros Mecânicos e Cinemáticos

| Propriedade Mecânica | Símbolo | Valor | Unidade |
| :--- | :-: | :-: | :--- |
| Passo / avanço por volta (*Lead Screw Pitch*) | $P$ | `42,4115` | mm / revolução |
| Curso linear útil máximo (`GUIA_MAX_TRAVEL_MM`) | $L_{\text{max}}$ | `670,0` | mm |
| Escala cinemática (`GUIA_MM_PER_PULSE`) | $K_{\text{mm}}$ | `0,0424115` | mm / pulso |
| Pulsos equivalentes por volta (4×) | $N_{\text{rev}}$ | `1000` | pulsos / rev *(250 PPR × 4)* |
| Banda morta de posição (`deadband_mm`) | $e_{\text{dead}}$ | `0,05` | mm |
| Fator EMA de velocidade (`alpha_vel`) | $\alpha_v$ | `0,20` | adimensional |
| Fator EMA da derivada (`alpha_d`) | $\alpha_d$ | `0,15` | adimensional |

> **Observação:** $\pi \times 13{,}50\;\text{mm} \approx 42{,}4115\;\text{mm/rev}$, e $42{,}4115 / 1000 = 0{,}0424115\;\text{mm/pulso}$.

### 8.2 Dimensões Estruturais e Posicionamento dos Sensores

| Componente / Característica Física | Dimensão | Unidade | Descrição / Notas |
| :--- | :-: | :-: | :--- |
| **Comprimento total da guia linear** | `800,00` | mm (`80 cm`) | Comprimento físico estrutural total do trilho |
| **Diâmetro interno do eixo do motor** | `13,50` | mm | Diâmetro interno do acoplamento / eixo |
| **Diâmetro externo do eixo do motor** | `16,04` | mm | Diâmetro externo do eixo do motor |
| **Largura física do sensor** | `24,30` | mm | Dimensão física da carcaça do sensor |
| **Origem física até sensor Home** | `37,68` | mm | Distância do início do trilho até o sensor Home |
| **Origem física até fim de curso FC0** | `700,00` | mm (`70 cm`) | Distância do início do trilho até o sensor FC0 |
| **Distância entre FC0 e FC1** | `9,18` | mm | Separação entre os fins de curso FC0 e FC1 |
| **FC1 até o final da guia** | `38,58` | mm | Distância entre o sensor FC1 e o fim do trilho (`800 mm`) |

> **Nota:** Os sensores físicos `FC0` e `FC1` estão presentes no layout mecânico da bancada, porém **não estão mapeados nem lidos** pelo firmware atual (apenas o sensor `Home` no GPIO 37 é lido; o limite superior é imposto por software em `670,0 mm`).

### 8.3 Layout Físico da Guia Linear

```text
  [Motor DC & Encoder Óptico]
  └─ Eixo: Ø interno 13.50 mm, Ø externo 16.04 mm
        │
        ▼
  [Acoplamento] ───► [Transmissão: 42.4115 mm/rev]
                           │
                           ▼ (Movimento do carro x(t))
  Início                                                                            Fim
  (0.0 mm)     [Sensor Home]                            [FC0]  [FC1]            (800.0 mm)
     │               │                                    │      │                   │
     ├──── 37.68mm ──┤──────────── 700.00mm ──────────────┼9.18mm┼──── 38.58mm ──────┤
     │               │                                    │      │                   │
     ▼               ▼                                    ▼      ▼                   ▼
 ┌───────────────────────────────────────────────────────────────────────────────────┐
 │                         Trilho da Guia Linear (800 mm Total)                      │
 └───────────────────────────────────────────────────────────────────────────────────┘
```
