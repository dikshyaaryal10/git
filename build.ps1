$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
New-Item -ItemType Directory -Force -Path 'bin' | Out-Null
g++ -std=c++17 -O2 'backend/chess_engine.cpp' -o 'bin/chess_engine.exe'
if ($LASTEXITCODE -ne 0) { throw 'Engine compilation failed.' }
Write-Host 'Built bin/chess_engine.exe'
