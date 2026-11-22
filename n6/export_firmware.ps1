# Odpowiednik n6/export_firmware.sh dla Windowsa:
# - stripuje build/n6.elf -> ../firmware/gameboy_n6_ram.elf
# - podpisuje build/n6.bin -> ../firmware/gameboy_n6_flash.bin (STM32_SigningTool_CLI)
# - aktualizuje adres startu PC=0x... w ../firmware/uruchom_nucleo.bat
param(
    [string]$ArmBin = "$env:USERPROFILE\.platformio\packages\toolchain-gccarmnoneeabi\bin",
    [string]$CubeBin = "C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin"
)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

$strip = Join-Path $ArmBin "arm-none-eabi-strip.exe"
$readelf = Join-Path $ArmBin "arm-none-eabi-readelf.exe"
$objcopy = Join-Path $ArmBin "arm-none-eabi-objcopy.exe"
$signing = Join-Path $CubeBin "STM32_SigningTool_CLI.exe"

if (-not (Test-Path "build\n6.elf")) {
    throw "Brak build\n6.elf - najpierw skompiluj firmware."
}

& $strip -o "..\firmware\gameboy_n6_ram.elf" "build\n6.elf"
& $objcopy -O binary "build\n6.elf" "build\n6.bin"

if (Test-Path $signing) {
    Remove-Item "..\firmware\gameboy_n6_flash.bin" -Force -ErrorAction SilentlyContinue
    & $signing -in "build\n6.bin" -nk -t fsbl -hv 2.3 --silent -align -o "..\firmware\gameboy_n6_flash.bin" -dump "..\firmware\gameboy_n6_flash.bin" | Out-Null
}

$entryLine = (& $readelf -h "build\n6.elf") | Select-String "Entry point address:"
$entryHex = ($entryLine.Line -split ":\s*")[1].Trim()
$entryVal = [Convert]::ToUInt32($entryHex, 16) -band 0xFFFFFFFE
$pcStr = "0x{0:X8}" -f $entryVal

$batPath = "..\firmware\uruchom_nucleo.bat"
$batContent = Get-Content $batPath -Raw
$batContent = $batContent -replace "PC=0x[0-9A-Fa-f]{8}", "PC=$pcStr"
Set-Content -Path $batPath -Value $batContent -NoNewline

Write-Host "firmware/ odswiezone, adres startu $pcStr"
