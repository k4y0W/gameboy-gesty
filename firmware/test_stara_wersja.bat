@echo off
rem Uruchamia STARA, SPRAWDZONA wersje (sam Snake) z pamieci RAM (jak run.sh na Macu). Nic nie zapisuje na stale:
rem po odlaczeniu zasilania program znika i trzeba uruchomic ten skrypt ponownie.
rem Zworka JP2 zostaje na 1. Uruchamiaj zaraz po podlaczeniu USB, bo dzialajacy program blokuje debuger.

setlocal
set "CLI=C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin"
if not exist "%CLI%\STM32_Programmer_CLI.exe" set "CLI=C:\Program Files (x86)\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin"
if not exist "%CLI%\STM32_Programmer_CLI.exe" (
    echo Nie znaleziono STM32_Programmer_CLI.exe. Zainstaluj STM32CubeProgrammer ze st.com.
    pause
    exit /b 1
)

rem PC = punkt startu z pliku test_stara_wersja.elf, MSP = koniec RAM programu.
"%CLI%\STM32_Programmer_CLI.exe" -c port=SWD mode=HOTPLUG ap=1 --halt -d "%~dp0test_stara_wersja.elf" -coreReg MSP=0x34200000 PC=0x34189EA0 --run

echo.
echo Jesli wyzej jest "Core run", konsola dziala. Przy kolejnym uruchomieniu najpierw odlacz i podlacz USB.
pause
