MCU     := atmega328p
AVR_GCC := /usr/bin/avr-gcc
OBJCOPY := /usr/bin/avr-objcopy
NGSPICE := /working_dir/c_79d78c9531d187da/VioMATRIXC/build-console/src/ngspice

CFLAGS  := -mmcu=$(MCU) -O2 -Wall -Wextra

.PHONY: all sim clean

all: firmware.hex

firmware.elf: firmware.c
	$(AVR_GCC) $(CFLAGS) -o $@ $<

firmware.hex: firmware.elf
	$(OBJCOPY) -O ihex -R .eeprom $< $@

sim: firmware.hex
	timeout 60 $(NGSPICE) -b circuit.cir

clean:
	rm -f firmware.elf firmware.hex *.dat *.raw
