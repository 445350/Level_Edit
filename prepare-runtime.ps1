# Makes an x86 import library for Miles (mss32.dll) from your own Renegade install.
# The game folder is only read. Output goes to build/runtime.
param([Parameter(Mandatory)][string]$GameDirectory)
$ErrorActionPreference = 'Stop'
$sourceDir = (Resolve-Path -LiteralPath $GameDirectory).Path
$destination = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot 'build/runtime'))
if ($destination.StartsWith($sourceDir.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase) -or
    $destination.Equals($sourceDir, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Runtime staging must be outside the game installation.'
}
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vsPath = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw 'Visual Studio C++ tools are required.' }
$toolsVersion = (Get-Content (Join-Path $vsPath 'VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt')).Trim()
$toolsPath = Join-Path $vsPath "VC/Tools/MSVC/$toolsVersion/bin/Hostx64/x86"
New-Item -ItemType Directory -Force -Path $destination | Out-Null
$dll = 'mss32'
$original = Join-Path $sourceDir "$dll.dll"
if (-not (Test-Path -LiteralPath $original)) { throw "Missing runtime: $original" }
Copy-Item -LiteralPath $original -Destination (Join-Path $destination "$dll.dll")
$exports = & (Join-Path $toolsPath 'dumpbin.exe') /nologo /exports $original
if ($LASTEXITCODE -ne 0) { throw "Unable to inspect $dll exports." }
$symbols = foreach ($line in $exports) {
    if ($line -match '^\s+(\d+)\s+[0-9A-F]+\s+[0-9A-F]+\s+(\S+)') {
        $ordinal = $Matches[1]
        $symbol = $Matches[2]
        # lib.exe adds the x86 C prefix; bind by the DLL's own ordinals.
        if ($symbol -match '^_[A-Za-z]\w*@\d+$') { $symbol = $symbol.Substring(1) }
        "$symbol @$ordinal NONAME"
    }
}
if (-not $symbols) { throw "No named exports in $dll." }
$definition = Join-Path $destination "$dll.def"
@("LIBRARY $dll.dll", 'EXPORTS') + $symbols | Set-Content -Encoding ascii -LiteralPath $definition
& (Join-Path $toolsPath 'lib.exe') /nologo /machine:x86 "/def:$definition" "/out:$(Join-Path $destination "$dll.lib")"
if ($LASTEXITCODE -ne 0) { throw "Unable to generate $dll import library." }
Write-Host "Made $dll.lib from $($symbols.Count) exports."
