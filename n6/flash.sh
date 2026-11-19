#!/bin/bash
# Wgrywa konsolę na stałe do zewnętrznej pamięci flash Nucleo (MX25UM51245G, adres 0x70000000).
# Po wgraniu i przełożeniu zworki JP2 (BOOT1) na 0 konsola startuje sama po włączeniu
# zasilania, bez Maca i bez run.sh: ROM procesora kopiuje program z flash do RAM i go uruchamia.
#
# Wgrywanie: JP2 w pozycji programowania (1), Nucleo przez hub USB, zaraz po podłączeniu
# (działający program blokuje debuger).
set -euo pipefail
cd "$(dirname "$0")"

PLUGINS=/Applications/STM32CubeIDE.app/Contents/Eclipse/plugins
PROGRAMMER_BIN=$(ls -d "$PLUGINS"/com.st.stm32cube.ide.mcu.externaltools.cubeprogrammer.macosaarch64_*/tools/bin | head -1)
LOADER="$PROGRAMMER_BIN/ExternalLoader/MX25UM51245G_STM32N6570-NUCLEO.stldr"

# Obraz z nagłówkiem, którego wymaga ROM (bez kluczy, bo płytka nie ma włączonego bezpiecznego startu).
make -j8 build/n6.signed.bin >/dev/null

"$PROGRAMMER_BIN/STM32_Programmer_CLI" -c port=SWD mode=HOTPLUG ap=1 -el "$LOADER" \
    -w build/n6.signed.bin 0x70000000 -v

echo
echo "Gotowe. Przełóż zworkę JP2 (BOOT1) na 0 i odłącz/podłącz zasilanie: konsola wystartuje sama."
echo "Żeby znowu wgrywać przez run.sh albo flash.sh, przełóż JP2 z powrotem na 1."
