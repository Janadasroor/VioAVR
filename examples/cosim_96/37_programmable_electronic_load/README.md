# 37: Closed-Loop Constant-Current (CC) Programmable Electronic Load

VioAVR + VioMATRIXC co-simulation example regulating a linear MOSFET electronic load in constant-current mode using an ATmega328P (@ 16 MHz).

## Architecture
- **MCU (`firmware.c`)**:
  - Timer1 8-bit Fast PWM (mode 5, **62.5 kHz**) on **PB1 (`do9`)** driving a 2-pole RC PWM DAC
  - **ADC0 (`PC0`, ch 16)** reads `0.5 Ω` precision shunt (`0.5 V` @ `1.0 A`, `1.0 V` @ `2.0 A`)
  - **ADC1 (`PC1`, ch 17)** reads current setpoint (`1.0 A → 2.0 A` at `t = 4 ms`)
  - Fixed-point PI loop actively rejects `V_dut` line step (`12 V → 18 V` at `t = 6 ms`)
- **Analog Stage (`circuit.cir`)**:
  - Stepped `V_dut` source, 2-pole RC PWM filter, linear behavioral sink, `0.5 Ω` shunt

## Build & Run
```bash
make all
make sim
```
