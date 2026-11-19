#!/bin/bash
# Wgrywa build/n6.elf do RAM przez ST-LINK i uruchamia. Program znika po odłączeniu zasilania.
# Wymaga JP2 (BOOT1) w pozycji programowania. Na Macu podłącz płytkę przez hub USB,
# bo bezpośrednio ST-LINK zgłaszał DEV_USB_COMM_ERR. Przed ponownym wgraniem odłącz
# i podłącz zasilanie, bo działający program blokuje połączenie debugera.
set -euo pipefail
cd "$(dirname "$0")"

PLUGINS=/Applications/STM32CubeIDE.app/Contents/Eclipse/plugins
PROGRAMMER_BIN=$(ls -d "$PLUGINS"/com.st.stm32cube.ide.mcu.externaltools.cubeprogrammer.macosaarch64_*/tools/bin | head -1)
READELF=$(ls "$PLUGINS"/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.*.macosaarch64_*/tools/bin/arm-none-eabi-readelf | head -1)

make -j8 >/dev/null

# Polecenie startu programatora zostawia procesor w ROM, więc PC i MSP ustawiamy ręcznie.
ENTRY=$("$READELF" -h build/n6.elf | awk '/Entry point/ {print $4}')
PC=$(printf '0x%08X' $((ENTRY & ~1)))
MSP=0x34200000

"$PROGRAMMER_BIN/STM32_Programmer_CLI" -c port=SWD mode=HOTPLUG ap=1 --halt -d build/n6.elf \
    -coreReg MSP="$MSP" PC="$PC" --run
