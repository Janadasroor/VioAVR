MCU     := atmega328p
F_CPU   := 16000000UL
CC      := avr-gcc
OBJCOPY := avr-objcopy
SIZE    := avr-size
CFLAGS  := -mmcu=$(MCU) -Os -DF_CPU=$(F_CPU) -Wall -Wextra

all: dab_fw.hex inv_fw.hex

dab_fw.elf: dab_fw.c
	$(CC) $(CFLAGS) $< -o $@
	$(SIZE) $@

inv_fw.elf: inv_fw.c
	$(CC) $(CFLAGS) $< -o $@
	$(SIZE) $@

%.hex: %.elf
	$(OBJCOPY) -O ihex -R .eeprom $< $@

clean:
	rm -f dab_fw.elf dab_fw.hex inv_fw.elf inv_fw.hex

.PHONY: all clean
