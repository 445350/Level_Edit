# Downloads the DirectX 8.1 D3DX build files into build/dependencies.
$ErrorActionPreference = 'Stop'
$dependencyDir = Join-Path $PSScriptRoot 'build/dependencies'
New-Item -ItemType Directory -Force -Path $dependencyDir | Out-Null

$sdkZip = Join-Path $dependencyDir 'extra-directx8.1.zip'
$sdkHash = '6A2CAA14D6F0536A19B4B97B7E7B815FB533DFFB901365A0EC8D3F02CE964C9D'
if (-not (Test-Path -LiteralPath $sdkZip)) {
    & curl.exe --fail --location --max-time 120 'https://www.seamless3d.com/tut/compile_source/extra-directx8.1.zip' --output $sdkZip
    if ($LASTEXITCODE -ne 0) { throw 'DirectX 8.1 dependency download failed.' }
}
if ((Get-FileHash -LiteralPath $sdkZip -Algorithm SHA256).Hash -ne $sdkHash) {
    throw 'DirectX 8.1 archive checksum mismatch. The downloaded file has not been extracted.'
}
Expand-Archive -LiteralPath $sdkZip -DestinationPath (Join-Path $dependencyDir 'directx81') -Force
Write-Host 'DirectX 8.1 build files are ready.'
