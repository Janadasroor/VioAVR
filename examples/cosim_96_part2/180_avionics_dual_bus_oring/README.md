# Example 180: Aerospace Dual-Redundant 28V Avionics Bus OR-ing & Fault Isolator

ATmega328P ideal-diode OR-ing controller managing dual-redundant 28V aircraft power buses (`Bus A` primary, `Bus B` backup). When Primary Bus A suffers a brownout/short fault (`6ms..12ms`), firmware isolates `SW_A`, seamlessly transfers the critical avionics load to Backup Bus B (`SW_B`), asserts `BUS_A_FAULT`, and restores Primary Bus A upon recovery (`>12ms`).

## Build & Simulate
```bash
make all
make sim
```
