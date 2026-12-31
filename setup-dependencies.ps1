# Downloads the DirectX 8.1 D3DX build files into build/dependencies.
$ErrorActionPreference = 'Stop'
$dependencyDir = Join-Path $PSScriptRoot 'build/dependencies'
New-Item -ItemType Directory -Force -Path $dependencyDir | Out-Null

$sdkZip = Join-Path $dependencyDir 'extra-directx8.1.zip'
$sdkHash = '6A2CAA14D6F0536A19B4B97B7E7B815FB533DFFB901365A0EC8D3F02CE964C9D'

function Test-Archive([string]$path) {
    (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -eq $sdkHash
}

# A copy left broken by an earlier try is fetched again.
if ((Test-Path -LiteralPath $sdkZip) -and -not (Test-Archive $sdkZip)) {
    Write-Warning 'The DirectX 8.1 archive from an earlier try is not complete or not the right file. Downloading it again.'
    Remove-Item -LiteralPath $sdkZip -Force
}
if (-not (Test-Path -LiteralPath $sdkZip)) {
    # It gets its real name only once its checksum is right.
    $partial = "$sdkZip.partial"
    & curl.exe --fail --location --max-time 120 'https://www.seamless3d.com/tut/compile_source/extra-directx8.1.zip' --output $partial
    if ($LASTEXITCODE -ne 0) {
        Remove-Item -LiteralPath $partial -Force -ErrorAction SilentlyContinue
        throw 'DirectX 8.1 dependency download failed. Run this script again to retry.'
    }
    if (-not (Test-Archive $partial)) {
        Remove-Item -LiteralPath $partial -Force
        throw 'DirectX 8.1 archive checksum mismatch. The downloaded file was deleted and nothing was extracted. Run this script again to retry.'
    }
    Move-Item -LiteralPath $partial -Destination $sdkZip -Force
}
Expand-Archive -LiteralPath $sdkZip -DestinationPath (Join-Path $dependencyDir 'directx81') -Force
Write-Host 'DirectX 8.1 build files are ready.'
