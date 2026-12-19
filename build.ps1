$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    wsl.exe -d $(if ($env:TDECK_WSL) { $env:TDECK_WSL } else { "brick-dev" }) -- bash build.sh
    if ($LASTEXITCODE -ne 0) { throw 'ESP-IDF build failed' }
    Get-FileHash dist/WiFrog.bin
} finally { Pop-Location }
