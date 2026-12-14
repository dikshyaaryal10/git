$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
if (!(Test-Path 'bin/chess_engine.exe') -or (Get-Item 'backend/chess_engine.cpp').LastWriteTime -gt (Get-Item 'bin/chess_engine.exe').LastWriteTime) {
    & '.\build.ps1'
}
python 'backend/app.py'
