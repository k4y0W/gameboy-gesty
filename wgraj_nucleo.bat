@echo off
rem Wgrywa konsole GAMEBOY na stale do pamieci flash Nucleo STM32N6.
rem Przed uruchomieniem: zworka JP2 na 1, Nucleo podlaczone przez USB (gniazdo ST-LINK).
rem Po sukcesie: odlacz USB, przeloz JP2 na 0, podlacz zasilanie - startuje menu GAMEBOY.

setlocal
set "CLI=C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin"
if not exist "%CLI%\STM32_Programmer_CLI.exe" set "CLI=C:\Program Files (x86)\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin"
if not exist "%CLI%\STM32_Programmer_CLI.exe" (
    echo Nie znaleziono STM32_Programmer_CLI.exe. Zainstaluj STM32CubeProgrammer ze st.com.
    pause
    exit /b 1
)

"%CLI%\STM32_Programmer_CLI.exe" -c port=SWD mode=HOTPLUG ap=1 -el "%CLI%\ExternalLoader\MX25UM51245G_STM32N6570-NUCLEO.stldr" -w "%~dp0gameboy_n6_flash.bin" 0x70000000 -v

echo.
echo Jesli wyzej jest "File download complete" i brak bledow weryfikacji:
echo odlacz USB, przeloz zworke JP2 na 0 i podlacz zasilanie.
pause
