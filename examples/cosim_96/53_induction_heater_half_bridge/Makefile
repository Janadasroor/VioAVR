CC      = /usr/bin/avr-gcc
OBJCOPY = /usr/bin/avr-objcopy
NGSPICE = ../../../../VioMATRIXC/build-console/src/ngspice

MCU     = atmega328p
CFLAGS  = -mmcu=$(MCU) -O2 -Wall -Wextra

all: firmware.hex

firmware.elf: firmware.c
	$(CC) $(CFLAGS) -o $@ $<

firmware.hex: firmware.elf
	$(OBJCOPY) -O ihex -R .eeprom $< $@

sim: firmware.hex
	timeout 60 $(NGSPICE) -b circuit.cir

clean:
	rm -f firmware.elf firmware.hex

.PHONY: all sim clean
