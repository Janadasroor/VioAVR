CC      = /usr/bin/avr-gcc
OBJCOPY = /usr/bin/avr-objcopy
NGSPICE = ../../../../VioMATRIXC/build-console/src/ngspice
CFLAGS  = -mmcu=atmega328p -O2 -Wall -Wextra

all: firmware.hex

firmware.elf: firmware.c
	$(CC) $(CFLAGS) -o $@ $<

firmware.hex: firmware.elf
	$(OBJCOPY) -O ihex -R .eeprom $< $@

sim: firmware.hex
	$(NGSPICE) -b circuit.cir

clean:
	rm -f firmware.elf firmware.hex *.raw *.dat
