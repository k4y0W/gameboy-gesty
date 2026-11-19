#!/bin/bash
# Odświeża gotowe pliki w ../firmware/ dla kogoś bez kompilatora (np. Windows):
#   gameboy_n6_ram.elf    do uruchamiania z RAM (uruchom_nucleo.bat)
#   gameboy_n6_flash.bin  do wgrania na stałe (wgraj_nucleo.bat)
# i wpisuje do uruchom_nucleo.bat aktualny adres startu programu.
set -euo pipefail
cd "$(dirname "$0")"

PLUGINS=/Applications/STM32CubeIDE.app/Contents/Eclipse/plugins
TOOLBIN=$(ls -d "$PLUGINS"/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.*.macosaarch64_*/tools/bin | head -1)

make -j8 build/n6.elf build/n6.signed.bin >/dev/null
"$TOOLBIN/arm-none-eabi-strip" -o ../firmware/gameboy_n6_ram.elf build/n6.elf
cp -f build/n6.signed.bin ../firmware/gameboy_n6_flash.bin
chmod 644 ../firmware/gameboy_n6_flash.bin ../firmware/gameboy_n6_ram.elf

ENTRY=$("$TOOLBIN/arm-none-eabi-readelf" -h build/n6.elf | awk '/Entry point/ {print $4}')
PC=$(printf '0x%08X' $((ENTRY & ~1)))
perl -pi -e "s/PC=0x[0-9A-Fa-f]{8}/PC=$PC/" ../firmware/uruchom_nucleo.bat
echo "firmware/ odświeżone, adres startu $PC"
