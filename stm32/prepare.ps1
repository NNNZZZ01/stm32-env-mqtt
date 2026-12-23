param([Parameter(Mandatory=$true)][string]$PackRoot)
$ErrorActionPreference = 'Stop'
$device = Join-Path $PackRoot 'Keil\STM32F4xx_DFP\1.0.8\Device'
$core = Join-Path $PackRoot 'ARM\CMSIS\5.0.1\CMSIS\Include'
$dest = Join-Path $PSScriptRoot 'vendor'
if (!(Test-Path "$device\StdPeriph_Driver\src\stm32f4xx_gpio.c") -or !(Test-Path "$core\core_cm4.h")) {
    throw 'Check Keil.STM32F4xx_DFP 1.0.8 and ARM.CMSIS 5.0.1 in PackRoot.'
}
New-Item -ItemType Directory -Path $dest -Force | Out-Null
New-Item -ItemType Directory -Path "$dest\device" -Force | Out-Null
Copy-Item "$device\Include\*.h" "$dest\device" -Force
Copy-Item "$device\Source\ARM\startup_stm32f40_41xxx.s" $dest -Force
foreach ($folder in @('cmsis','inc','src')) {
    New-Item -ItemType Directory -Path (Join-Path $dest $folder) -Force | Out-Null
}
Copy-Item "$core\*.h" "$dest\cmsis" -Force
Copy-Item "$device\StdPeriph_Driver\inc\*.h" "$dest\inc" -Force
foreach ($driver in @('gpio','rcc','usart','spi','i2c','dma')) {
    Copy-Item "$device\StdPeriph_Driver\src\stm32f4xx_$driver.c" "$dest\src" -Force
}
Write-Output 'Dependencies ready. Open EnvStation.uvprojx in Keil.'
