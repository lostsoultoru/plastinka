# Builds the firmware into .\build (Arduino IDE must be installed). -Test uses internal flash instead of the card.
param([switch]$Test)
$cli = "$env:ProgramFiles\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
$out = if ($Test) { "$PSScriptRoot\build-test" } else { "$PSScriptRoot\build" }
$extra = if ($Test) { @('--build-property', 'compiler.cpp.extra_flags=-DFLASHCARD') } else { @() }
$fqbn = if ($Test) { 'esp32:esp32:esp32' } else { 'esp32:esp32:esp32:PartitionScheme=min_spiffs' }
& $cli compile --fqbn $fqbn --jobs 6 @extra --build-path $out "$PSScriptRoot\Plastinka"
