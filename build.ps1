# Configures and builds LevelEdit.exe with Visual Studio 2022 (x86).
param([ValidateSet('Release','Debug')][string]$Configuration = 'Release')
$ErrorActionPreference = 'Stop'
$buildDir = Join-Path $PSScriptRoot 'build/vs2022'
& cmake -S $PSScriptRoot -B $buildDir -G 'Visual Studio 17 2022' -A Win32
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
& cmake --build $buildDir --config $Configuration --target LevelEdit -- /m
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
Write-Host "Built $(Join-Path $buildDir "bin/$Configuration/LevelEdit.exe")"
