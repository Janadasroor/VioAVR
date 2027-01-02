# 124: Robotic Prosthetic Gripper Adaptive Force-Feedback Controller

VioAVR + VioMATRIXC co-simulation of an ATmega328P adaptive force-feedback controller driving a 12 V DC gripper motor (`R = 4 ohm`, `L = 500 uH`) onto a fragile object.

## Architecture
- **MCU**: ATmega328P @ 16 MHz (`firmware.c` -> `firmware.hex`)
- **Motor Drive**: Timer1 Fast PWM (`20 kHz`, mode 14, `ICR1 = 799`) on `PB1` (`OC1A` / `do9`) with freewheeling diode and `0.2 ohm` current shunt (`5x` amp -> `1.0 V/A`).
- **Sensors**: FSR contact force (`v_force`) on `ADC0` (`channel=16`) and filtered motor current (`i_filt`) on `ADC1` (`channel=17`).
- **Control**: Approach at `50%` duty until jaw contact, then damped PI force regulation to `2.00 V` (`ADC = 410`) with anti-crush current limiting (`2.5 A`).
- **Status**: `GRIP_HOLD` asserted HIGH on `PB0` (`do8`) when `v_force` stabilizes within `[1.75 V, 2.25 V]`.

## Build & Run
```bash
make        # compiles firmware.elf and firmware.hex
make sim    # runs ngspice batch co-simulation (circuit.cir)
```
