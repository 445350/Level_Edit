# Configures and builds LevelEdit.exe with Visual Studio 2022 (x86).
# -OfficialRelease makes a build that updates itself from the official releases.
param([ValidateSet('Release','Debug')][string]$Configuration = 'Release', [switch]$OfficialRelease)
$ErrorActionPreference = 'Stop'
$buildDir = Join-Path $PSScriptRoot 'build/vs2022'
# The editor needs MFC and ATL. Pick a Visual Studio that has them; an existing build folder keeps its own.
$instance = @()
if (-not (Test-Path -LiteralPath (Join-Path $buildDir 'CMakeCache.txt'))) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    $vsPath = if (Test-Path -LiteralPath $vswhere) {
        & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.ATLMFC -property installationPath
    }
    if ($vsPath) { $instance = @("-DCMAKE_GENERATOR_INSTANCE=$($vsPath.Replace('\', '/'))") }
    else { Write-Warning 'No Visual Studio 2022 with C++ MFC and ATL was found, so CMake chooses one. The build needs both components (see BUILDING.md).' }
}
& cmake -S $PSScriptRoot -B $buildDir -G 'Visual Studio 17 2022' -A Win32 @instance "-DLEVELEDIT_OFFICIAL_RELEASE=$(if($OfficialRelease) { 'ON' } else { 'OFF' })"
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
& cmake --build $buildDir --config $Configuration --target LevelEdit -- /m
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
Write-Host "Built $(Join-Path $buildDir "bin/$Configuration/LevelEdit.exe")"
