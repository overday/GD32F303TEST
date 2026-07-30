PROJECT := gd32f303test

FIRMWARE_DIR := GD32F30x_Firmware_Library_V3.0.3/Firmware
CMSIS_DIR := $(FIRMWARE_DIR)/CMSIS
GD32_CMSIS_DIR := $(CMSIS_DIR)/GD/GD32F30x
PERIPH_DIR := $(FIRMWARE_DIR)/GD32F30x_standard_peripheral

MCU_VARIANT ?= gd32f303xE
DEVICE_DEFINE ?= GD32F30X_HD
STARTUP ?= $(GD32_CMSIS_DIR)/Source/GCC/startup_gd32f30x_hd.S
LDSCRIPT ?= $(GD32_CMSIS_DIR)/Source/GCC/Ld/$(MCU_VARIANT)_flash.ld

BUILD_DIR := build
PREFIX ?= arm-none-eabi-
CC := $(PREFIX)gcc
AS := $(PREFIX)gcc
OBJCOPY := $(PREFIX)objcopy
SIZE := $(PREFIX)size

CPU_FLAGS := -mcpu=cortex-m4 -mthumb
DEFINES := -DUSE_STDPERIPH_DRIVER -D$(DEVICE_DEFINE)
INCLUDES := \
	-Iinclude \
	-Isrc \
	-I$(GD32_CMSIS_DIR)/Include \
	-I$(CMSIS_DIR)/Core/Include \
	-I$(PERIPH_DIR)/Include

CFLAGS := $(CPU_FLAGS) -O0 -g3 -ffunction-sections -fdata-sections -Wall -Wextra $(DEFINES) $(INCLUDES)
ASFLAGS := $(CPU_FLAGS) -x assembler-with-cpp $(DEFINES) $(INCLUDES)
LDFLAGS := $(CPU_FLAGS) -T$(LDSCRIPT) -Wl,--gc-sections -Wl,-Map=$(BUILD_DIR)/$(PROJECT).map --specs=nano.specs --specs=nosys.specs

APP_SRCS := $(wildcard \
	src/*.c \
	src/board/*.c \
	src/chip/*.c \
	src/network/*.c \
	src/protocol/*.c \
	src/rfid/*.c)
PERIPH_SRCS := $(wildcard $(PERIPH_DIR)/Source/*.c)
CMSIS_SRCS := $(GD32_CMSIS_DIR)/Source/system_gd32f30x.c
SRCS := $(APP_SRCS) $(PERIPH_SRCS) $(CMSIS_SRCS)

OBJS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(SRCS))
OBJS += $(BUILD_DIR)/$(STARTUP).o

.PHONY: all clean size

all: $(BUILD_DIR)/$(PROJECT).elf $(BUILD_DIR)/$(PROJECT).hex $(BUILD_DIR)/$(PROJECT).bin size

$(BUILD_DIR)/$(PROJECT).elf: $(OBJS)
	$(CC) $(OBJS) $(LDFLAGS) -o $@

$(BUILD_DIR)/%.hex: $(BUILD_DIR)/%.elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD_DIR)/%.bin: $(BUILD_DIR)/%.elf
	$(OBJCOPY) -O binary $< $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.S.o: %.S
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) -c $< -o $@

size: $(BUILD_DIR)/$(PROJECT).elf
	$(SIZE) $<

clean:
	rm -rf $(BUILD_DIR)
