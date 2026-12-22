# Builds Westwood's mission scripts (scripts.dll) from the script kit, for the folder beside
# LevelEdit.exe. The editor reads script names and settings from it for mods without scripts
# of their own. Needs Visual Studio 2019 or newer with the C++ tools.
param(
    [Parameter(Mandatory)][string]$Kit,
    [Parameter(Mandatory)][string]$OutDll
)
$ErrorActionPreference = 'Stop'
$Kit = (Resolve-Path $Kit).Path
$obj = Join-Path ([IO.Path]::GetTempPath()) ("leveledit-scripts-" + [guid]::NewGuid())
New-Item -ItemType Directory $obj | Out-Null
try {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'No Visual Studio with the C++ tools was found.' }
    $sources = Get-ChildItem $Kit -Filter *.cpp | Where-Object { $_.Name -notmatch '^LevelEditMonitor\.cpp$' }
    $sources | ForEach-Object { '"' + $_.FullName + '"' } | Set-Content -Encoding ascii (Join-Path $obj 'kit.rsp')
    $cmd = @"
@echo off
call "$vs\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul 2>&1 || exit /b 90
cd /d "$obj" || exit /b 91
cl /nologo /c /MP /MT /O1 /EHsc /Zc:forScope- /Zc:strictStrings- /w /D WIN32 /D _WINDOWS /D NDEBUG /D BUILDING_DLL /D _CRT_SECURE_NO_WARNINGS /D _CRT_NONSTDC_NO_DEPRECATE /I"$Kit" @kit.rsp || exit /b 92
link /nologo /DLL /IMPLIB:scripts.lib /OUT:"$OutDll" *.obj user32.lib kernel32.lib winmm.lib || exit /b 93
"@
    Set-Content -Encoding ascii (Join-Path $obj 'build.cmd') $cmd
    & cmd /c (Join-Path $obj 'build.cmd') > (Join-Path $obj 'build.log') 2>&1
    if ($LASTEXITCODE) { Get-Content (Join-Path $obj 'build.log') -Tail 30; throw "Building scripts.dll failed ($LASTEXITCODE)" }
}
finally {
    Remove-Item -Recurse -Force $obj -ErrorAction SilentlyContinue
}
