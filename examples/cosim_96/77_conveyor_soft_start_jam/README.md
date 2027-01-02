# 77: Industrial Conveyor Motor Soft-Starter with Locked-Rotor Jam Detection & Trip

VioAVR + VioMATRIXC co-simulation example driving a 24 V DC conveyor motor with soft-start PWM ramping and sustained overcurrent jam trip using an ATmega328P (@ 16 MHz).

## Architecture
- **MCU (`firmware.c`)**:
  - **PB1 (`OC1A / do9`)**: Timer1 9-bit Fast PWM (**31.25 kHz**), ramping smoothly `0% → 80%` over `~4 ms`
  - **ADC0 (`PC0`, ch 16)**: Reads RC-filtered `0.25 Ω` current shunt (`1.0 V` @ `4.0 A`)
  - **PB0 (`do8`)**: Asserts `JAM_FAULT` and trips motor OFF after `> 1.0 ms` sustained overcurrent (`> 4.0 A`)
- **Electromechanical Stage (`circuit.cir`)**:
  - `24 V` DC motor (`R_a = 2 Ω`, `L_a = 2 mH`, `K_e = K_t = 0.08`, `J = 2e-5`, `B = 2e-4`)
  - Heavy mechanical jam torque (`T_jam = 0.5 N·m`) applied at `t = 8 ms`

## Build & Run
```bash
make all
make sim
```
