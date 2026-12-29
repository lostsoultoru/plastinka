# First installation (board in BOOT mode). Changes the partition table to two 1.9 MB slots.
# Calibration and settings (NVS at 0x9000) are not touched. Later updates: python tools\update.py
param([Parameter(Mandatory)][string]$Port)
$tool = "$env:LOCALAPPDATA\Arduino15\packages\esp32\tools\esptool_py\5.0.0\esptool.exe"
$app0 = "$env:LOCALAPPDATA\Arduino15\packages\esp32\hardware\esp32\3.3.0\tools\partitions\boot_app0.bin"
$b = "$PSScriptRoot\build\Plastinka.ino"
& $tool --port $Port --baud 460800 --before no-reset --after hard-reset write-flash 0x8000 "$b.partitions.bin" 0xe000 $app0 0x10000 "$b.bin"
