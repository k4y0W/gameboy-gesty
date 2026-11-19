#!/bin/bash
# Ładuje firmware do RAM przez USB (złącze CN8), bez użycia ST-LINK.
# Wymaga JP1 (BOOT0) = 1 i JP2 (BOOT1) = 0 oraz kabli w CN10 (zasilanie) i CN8 (dane).
# Program znika po odłączeniu zasilania.
set -euo pipefail
cd "$(dirname "$0")"

PLUGINS=/Applications/STM32CubeIDE.app/Contents/Eclipse/plugins
PROGRAMMER_BIN=$(ls -d "$PLUGINS"/com.st.stm32cube.ide.mcu.externaltools.cubeprogrammer.macosaarch64_*/tools/bin | head -1)

make -j8 build/n6.signed.bin >/dev/null
"$PROGRAMMER_BIN/STM32_Programmer_CLI" -c port=usb1 -d build/n6.signed.bin 0x1 -s noack
