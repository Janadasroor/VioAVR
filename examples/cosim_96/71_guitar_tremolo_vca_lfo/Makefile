MCU     := atmega328p
CC      := /usr/bin/avr-gcc
OBJCOPY := /usr/bin/avr-objcopy
CFLAGS  := -mmcu=$(MCU) -O2 -Wall -Wextra
NGSPICE := /working_dir/c_79d78c9531d187da/VioMATRIXC/build-console/src/ngspice

.PHONY: all sim clean

all: firmware.hex

firmware.elf: firmware.c
	$(CC) $(CFLAGS) -o $@ $<

firmware.hex: firmware.elf
	$(OBJCOPY) -O ihex -R .eeprom $< $@

sim: firmware.hex
	timeout 60 $(NGSPICE) -b circuit.cir

clean:
	rm -f firmware.elf firmware.hex
