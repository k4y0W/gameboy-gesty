# Firmware konsoli GESTOBOY na STM32N6 (menu, Snake, Dino, gesty z ESP32-CAM).
#   make        buduje build/n6.elf
#   ./run.sh    wgrywa do RAM przez ST-LINK (po odłączeniu zasilania program znika)
#   ./flash.sh  wgrywa na stałe do pamięci flash: z JP2 na 0 konsola startuje sama
#   ./load_usb.sh  wgrywa do RAM przez USB CN8, bez ST-LINK

IDE_PLUGINS := /Applications/STM32CubeIDE.app/Contents/Eclipse/plugins
TOOLBIN := $(firstword $(wildcard $(IDE_PLUGINS)/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.*.macosaarch64_*/tools/bin))
CC := $(TOOLBIN)/arm-none-eabi-gcc
SIZE := $(TOOLBIN)/arm-none-eabi-size
OBJCOPY := $(TOOLBIN)/arm-none-eabi-objcopy
SIGNING_TOOL := $(firstword $(wildcard $(IDE_PLUGINS)/com.st.stm32cube.ide.mcu.externaltools.cubeprogrammer.macosaarch64_*/tools/bin/STM32_SigningTool_CLI))

BUILD := build
TARGET := $(BUILD)/n6.elf
LDSCRIPT := vendor/template/STM32N657X0HXQ_AXISRAM2_fsbl.ld

APP_SRC := src/main.c src/lcd.c src/game_screen.c src/input.c src/buzzer.c src/menu_screen.c src/camera.c \
           src/snake_screen.c src/dino_screen.c src/photo_screen.c src/name_screen.c \
           ../core/src/snake.c ../core/src/dino.c ../core/src/scoreboard.c ../core/src/name_entry.c \
           ../core/src/frame_protocol.c ../core/src/gesture.c ../core/src/hand.c ../core/src/gesture_net.c
VENDOR_SRC := vendor/template/system_stm32n6xx_fsbl.c $(wildcard vendor/hal/Src/*.c)
ASM_SRC := vendor/template/startup_stm32n657x0hxq_fsbl.s

CPU := -mcpu=cortex-m55 -mthumb -mfpu=auto -mfloat-abi=hard  # auto: FPU i Helium (MVE)
DEFS := -DUSE_HAL_DRIVER -DSTM32N657xx
INCLUDES := -Isrc -I../core/include -Ivendor/template -Ivendor/hal/Inc -Ivendor/hal/Inc/Legacy \
            -Ivendor/cmsis_device -Ivendor/cmsis_core
CFLAGS := $(CPU) $(DEFS) $(INCLUDES) -std=gnu11 -O2 -g3 -ffunction-sections -fdata-sections \
          -mcmse -MMD -MP $(EXTRA_CFLAGS)
APP_WARNINGS := -Wall -Wextra -Werror
LDFLAGS := $(CPU) -T$(LDSCRIPT) -Wl,--gc-sections -Wl,-Map=$(BUILD)/n6.map -Wl,--no-warn-rwx-segments \
           --specs=nano.specs --specs=nosys.specs
LDLIBS := -lm -lc

APP_OBJ := $(APP_SRC:%.c=$(BUILD)/%.o)
VENDOR_OBJ := $(VENDOR_SRC:%.c=$(BUILD)/%.o)
ASM_OBJ := $(ASM_SRC:%.s=$(BUILD)/%.o)
OBJ := $(APP_OBJ) $(VENDOR_OBJ) $(ASM_OBJ)

all: $(TARGET)

$(TARGET): $(OBJ) $(LDSCRIPT)
	$(CC) $(LDFLAGS) $(OBJ) $(LDLIBS) -o $@
	$(SIZE) $@

$(BUILD)/n6.bin: $(TARGET)
	$(OBJCOPY) -O binary $< $@

# Pusty nagłówek bez kluczy, jakiego wymaga ROM przy starcie z flash (flash.sh) albo z USB.
$(BUILD)/n6.signed.bin: $(BUILD)/n6.bin
	rm -f $@
	"$(SIGNING_TOOL)" -in $< -nk -t fsbl -hv 2.3 --silent -align -o $@ -dump $@

# Model liczy najwięcej, więc dostaje mocniejszą optymalizację.
$(BUILD)/../core/src/gesture_net.o: CFLAGS += -O3

$(APP_OBJ): $(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(APP_WARNINGS) -c $< -o $@

$(VENDOR_OBJ): $(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(ASM_OBJ): $(BUILD)/%.o: %.s
	@mkdir -p $(dir $@)
	$(CC) $(CPU) -c $< -o $@

clean:
	rm -rf $(BUILD)

-include $(OBJ:.o=.d)

.PHONY: all clean
