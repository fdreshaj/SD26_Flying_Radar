# Command-line build for SDMay27_MCU using the toolchain bundled with STM32CubeIDE.
#   .\build.ps1            incremental Debug build (needs Debug/ makefiles from a prior IDE/headless build)
#   .\build.ps1 -Clean     clean, then build
#   .\build.ps1 -Headless  full headless CubeIDE build (regenerates Debug/ makefiles; IDE must not have its workspace open on this project)
#   .\build.ps1 -Flash     build, then flash Debug/SDMay27_MCU.elf over ST-LINK SWD
param(
    [switch]$Clean,
    [switch]$Headless,
    [switch]$Flash,
    [string]$CubeIde = $(if ($env:STM32CUBEIDE) { $env:STM32CUBEIDE } else { 'C:\ST\STM32CubeIDE_2.1.1\STM32CubeIDE' })
)
$ErrorActionPreference = 'Stop'
$proj = $PSScriptRoot
$plugins = Join-Path $CubeIde 'plugins'

function Find-ToolDir([string]$pattern) {
    $d = Get-ChildItem $plugins -Directory -Filter $pattern | Sort-Object Name -Descending | Select-Object -First 1
    if (-not $d) { throw "Could not find plugin '$pattern' under $plugins (set -CubeIde or `$env:STM32CUBEIDE)" }
    Join-Path $d.FullName 'tools\bin'
}

$gccBin  = Find-ToolDir '*externaltools.gnu-tools-for-stm32*'
$makeBin = Find-ToolDir '*externaltools.make.win32*'
$env:PATH = "$gccBin;$makeBin;$env:PATH"

if ($Headless -or -not (Test-Path (Join-Path $proj 'Debug\makefile'))) {
    $ws = Join-Path $env:TEMP 'sdmay27-cubeide-headless-ws'
    & (Join-Path $CubeIde 'stm32cubeidec.exe') --launcher.suppressErrors -nosplash `
        -application org.eclipse.cdt.managedbuilder.core.headlessbuild `
        -data $ws -import $proj -build 'SDMay27_MCU/Debug'
} else {
    if ($Clean) { make -C (Join-Path $proj 'Debug') clean }
    make -C (Join-Path $proj 'Debug') -j8 all
}
if ($LASTEXITCODE -ne 0) { throw "Build failed (exit $LASTEXITCODE)" }

if ($Flash) {
    $prog = Join-Path (Find-ToolDir '*externaltools.cubeprogrammer*') 'STM32_Programmer_CLI.exe'
    & $prog -c port=SWD -w (Join-Path $proj 'Debug\SDMay27_MCU.elf') -v -rst
    if ($LASTEXITCODE -ne 0) { throw "Flash failed (exit $LASTEXITCODE)" }
}
