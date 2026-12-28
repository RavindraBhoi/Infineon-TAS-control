PROJECT   := Blinky_LED_1_KIT_TC397_TFT
BUILD_DIR := build

CC      := tricore-elf-gcc
OBJCOPY := tricore-elf-objcopy
SIZE    := tricore-elf-size

LDSCRIPT := Lcf_Gnuc_Tricore_Tc.lsl

# Gather all .c files excluding Tasking-only files if any
SRCS := $(shell find . -maxdepth 1 -name '*.c') \
        $(shell find Configurations Libraries -name '*.c' 2>/dev/null)

# Gather all directories containing .h files
INCDIRS := . $(shell find Configurations Libraries -type d 2>/dev/null)
INCLUDES := $(addprefix -I,$(INCDIRS))

CFLAGS  := -mcpu=tc39xx -O2 -g -Wall -ffunction-sections -fdata-sections $(INCLUDES)
LDFLAGS := -mcpu=tc39xx -T$(LDSCRIPT) -Wl,--gc-sections -Wl,-Map=$(BUILD_DIR)/$(PROJECT).map

OBJS := $(patsubst ./%.c,$(BUILD_DIR)/%.o,$(patsubst %.c,$(BUILD_DIR)/%.o,$(SRCS)))
ELF  := $(BUILD_DIR)/$(PROJECT).elf
HEX  := $(BUILD_DIR)/$(PROJECT).hex
BIN  := $(BUILD_DIR)/$(PROJECT).bin

.PHONY: all clean

all: $(ELF) $(HEX) $(BIN)
	$(SIZE) $(ELF)

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(ELF): $(OBJS) $(LDSCRIPT)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(LDFLAGS) $(OBJS) -o $@

$(HEX): $(ELF)
	$(OBJCOPY) -O ihex $< $@

$(BIN): $(ELF)
	$(OBJCOPY) -O binary $< $@

clean:
	rm -rf $(BUILD_DIR)
