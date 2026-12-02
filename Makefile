# mallu firmware (DF5LC, OK8LC) for the Quansheng UV-K5 V1
#   make          -> firmware.bin and firmware.packed.bin (flash the packed one)
#   make clean

TARGET   = firmware
NAME     = MALLU
VERSION  = 1.8

OBJS  = start.o init.o main.o board.o font.o gfx.o radio.o settings.o menu.o mainscreen.o
OBJS += modem.o sms.o smsui.o textin.o launcher.o netui.o pclink.o diag.o fmradio.o fc.o pocsag.o ax25.o
OBJS += driver/bk1080.o driver/bk4819.o driver/gpio.o driver/keyboard.o driver/i2c.o driver/spi.o
OBJS += driver/adc.o driver/eeprom.o driver/st7565.o driver/system.o driver/systick.o driver/uart.o
OBJS += external/printf/printf.o

CC      = arm-none-eabi-gcc
OBJCOPY = arm-none-eabi-objcopy
SIZE    = arm-none-eabi-size
PYTHON ?= python

INC  = -I .
INC += -I external/CMSIS_5/CMSIS/Core/Include
INC += -I external/CMSIS_5/Device/ARM/ARMCM0/Include

ASFLAGS = -c -mcpu=cortex-m0
CFLAGS  = -Os -flto -fno-inline-small-functions -mcpu=cortex-m0 -mthumb -std=c2x -Wall -Wextra -Werror
CFLAGS += -fshort-enums -fno-delete-null-pointer-checks -ffunction-sections -fdata-sections -MMD
CFLAGS += -DPRINTF_INCLUDE_CONFIG_H
LDFLAGS = -Os -flto -fno-inline-small-functions -mcpu=cortex-m0 -mthumb -nostartfiles -Wl,-T,firmware.ld -Wl,--gc-sections -z noexecstack --specs=nano.specs

all: $(TARGET).packed.bin

$(TARGET).packed.bin: $(TARGET).bin
	$(PYTHON) fw-pack.py $< $(NAME) $(VERSION) $@

$(TARGET).bin: $(TARGET)
	$(OBJCOPY) -O binary $< $@
	$(SIZE) $<

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) $^ -o $@

%.o: %.c
	$(CC) $(CFLAGS) $(INC) -c $< -o $@

%.o: %.S
	$(CC) $(ASFLAGS) $< -o $@

clean:
	rm -f $(TARGET) $(TARGET).bin $(TARGET).packed.bin $(OBJS) $(OBJS:.o=.d)

-include $(OBJS:.o=.d)
