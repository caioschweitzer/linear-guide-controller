# Chapter 1: System Overview & Physical Kinematics

## 1. Executive Summary & Problem Statement

The ESP32-S3 Linear Actuator Controller is an embedded positioning system built on a **4-layer Object-Oriented C architecture** (`HAL` → `Drivers` → `Máquina` → `Aplicação`) with **Control Block Functions** (`main/blocos/control_blocks.h`) that mirror classical control engineering block diagrams wire-by-wire.

Linear actuators driven by DC motors paired with optical quadrature encoders address three core control challenges:
1. **Kinematic Scale Conversion**: Hardware X4 quadrature pulse counting (`PCNT`) mapped deterministically to linear displacement (`mm`).
2. **Velocity Estimation & Noise Filtering**: Numerical differentiation (`blk_derivative`) smoothed via a 1st-order Exponential Moving Average filter (`blk_lowpass_ema`) to suppress quantization noise.
3. **Overrun & Mechanical Safety**: Physical rail limits ($L_{\text{max}} = 670.0\text{ mm}$) protected by setpoint clamping (`blk_clamp`), deadband (`blk_deadband`), anti-windup integration (`blk_integrator_aw`), Home sensor homing, and IRAM Emergency Stop preemption.

---

## 2. Mechanical System Parameters & Physical Geometry

### 2.1 Kinematic & Motion Parameters

| Mechanical Property | Symbol | Numerical Value | Physical Unit |
| :--- | :--- | :--- | :--- |
| Lead Screw Pitch | $P$ | `42.4115` | mm / revolution |
| Maximum Linear Travel | $L_{\text{max}}$ | `670.0` | mm |
| Kinematic Scale (`GUIA_MM_PER_PULSE`) | $K_{\text{mm}}$ | `0.0424115` | mm / pulse |
| Position Deadband (`deadband_mm`) | $e_{\text{dead}}$ | `0.05` | mm |
| Velocity EMA Filter Factor (`alpha_vel`) | $\alpha_v$ | `0.20` | dimensionless |
| Derivative EMA Filter Factor (`alpha_d`) | $\alpha_d$ | `0.15` | dimensionless |

### 2.2 Mechanical Structural & Sensor Spatial Dimensions

| Component / Physical Feature | Dimension | Physical Unit | Description / Notes |
| :--- | :--- | :--- | :--- |
| **Linear Guide Total Length** | `800.00` | mm (`80 cm`) | Total physical structural length of the rail |
| **Motor Shaft Inner Diameter** | `13.50` | mm | Shaft bore / coupling inner diameter |
| **Motor Shaft Outer Diameter** | `16.04` | mm | Shaft external diameter |
| **Sensor Physical Dimension** | `24.30` | mm | Physical width of sensor housing |
| **Start Datum to Home Sensor** | `37.68` | mm | Distance from physical start datum to Home sensor |
| **Start Datum to FC0 Sensor** | `700.00` | mm (`70 cm`) | Distance from physical start datum to limit switch FC0 |
| **Inter-Sensor Distance (FC0 to FC1)** | `9.18` | mm | Separation distance between limit switches FC0 and FC1 |
| **End of Guide to FC1 Sensor** | `38.58` | mm | Distance from physical rail end to limit switch FC1 |

### 2.3 Physical System Layout

```text
  [DC Motor & Optical Encoder]
  └─ Shaft: ID 13.50 mm, OD 16.04 mm
        │
        ▼
   [Coupling] ───► [Lead Screw: Pitch 42.4115 mm/rev]
                         │
                         ▼ (Carriage Motion x(t))
   Start                                                                             End
   (0.0 mm)     [Home Sensor]                           [FC0]  [FC1]               (800.0 mm)
      │               │                                   │      │                     │
      ├──── 37.68mm ──┤──────────── 700.00mm ─────────────┼9.18mm┼───── 38.58mm ───────┤
      │               │                                   │      │                     │
      ▼               ▼                                   ▼      ▼                     ▼
  ┌──────────────────────────────────────────────────────────────────────────────────────┐
  │                           Linear Guide Rail (800 mm Total)                           │
  └──────────────────────────────────────────────────────────────────────────────────────┘
```

---

## 3. Control Block Diagram (`main/blocos/control_blocks.h`)

Inside `guia_linear_t::step(self, dt)` (`main/maquina/guia_linear.c`), the closed-loop controller is constructed directly from modular C block functions:

```text
  raw_pulses ──►[ blk_gain(K_mm) ]──► pos_mm ──►[ blk_derivative ]──►[ blk_lowpass_ema ]──► vel_mm_s
                                        │
  setpoint ──►[ blk_clamp 0..670 ]──►( Σ )──► erro ──►[ blk_deadband ]──┬──►[ blk_gain(Kp) ]────────────►( Σ )
                                     -  ▲                               ├──►[ blk_integrator_aw(Ki) ]───►( Σ )──►[ blk_saturation ]──► effort (%)
                                        │                               └──►[ blk_derivative(-pos) +    ►( Σ )      [-100..+100]
                                        │                                     blk_lowpass_ema + gain(Kd)]  │             │
                                        └──────────────────────────────────────────────────────────────────┴─────────────┘ (is_saturated feedback)
```

### 3.1 Mathematical Formulation of Blocks
- **Position Conversion**: $x(k) = \text{blk\_gain}(C(k), K_{\text{mm}}) = C(k) \cdot 0.0424115$
- **Time Derivative (`blk_derivative`)**: $v_{\text{raw}}(k) = \frac{x(k) - x(k-1)}{\Delta t}$ with first-cycle kick suppression and $\Delta t > 0.0001\text{ s}$ guardrail.
- **EMA Low-Pass Filter (`blk_lowpass_ema`)**: $y(k) = \alpha \cdot u(k) + (1 - \alpha) \cdot y(k-1)$.
- **Conditional Anti-Windup Integrator (`blk_integrator_aw`)**: Freezes accumulation when the actuator output is saturated (`is_saturated == true`) and clamps accumulator to $[-100\%, +100\%]$.
- **Derivative on Measurement**: Computed on $-x(k)$ rather than error $e(k)$ to eliminate derivative kick on setpoint steps.

---

## 4. Control Loop Specifications

- **Control Loop Frequency**: `1000 Hz` (`dt = 0.001 s`, `CONFIG_FREERTOS_HZ = 1000`, stepped deterministically on Core 1 by `GuiaControl1000Hz` / `app_control_task_core1`). `guia_linear_t::step(self, dt)` is fully frequency-agnostic.
- **Native Sine-Wave Generator**: Computes $x_{\text{ref}}(t) = \text{clamp}(C + A \sin(2\pi f t), 0, 670)$ directly inside the `1000 Hz` (`1 ms`) loop when `sine_active` is enabled.
- **Position Deadband**: $\pm 0.05\text{ mm}$ (resets integrator and sets motor effort to `0.0%` inside deadband).
- **Actuator Saturation**: $[-100.0\%, +100.0\%]$ PWM duty cycle driven through `servo_motor_t` → `motor_t` → `pwm_t` (MCPWM 20 kHz).
