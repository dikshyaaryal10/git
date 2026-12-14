$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

$url = 'http://127.0.0.1:8000/'
$ready = $false
try {
    $response = Invoke-WebRequest -Uri $url -UseBasicParsing -TimeoutSec 1
    $ready = $response.StatusCode -eq 200
} catch {
    Start-Process -FilePath 'python' -ArgumentList 'backend/app.py' -WorkingDirectory $PSScriptRoot -WindowStyle Hidden
}

if (-not $ready) {
    for ($attempt = 0; $attempt -lt 30; $attempt++) {
        try {
            $response = Invoke-WebRequest -Uri $url -UseBasicParsing -TimeoutSec 1
            if ($response.StatusCode -eq 200) { $ready = $true; break }
        } catch {
            Start-Sleep -Milliseconds 400
        }
    }
}

if (-not $ready) { throw 'Chess could not start. Run build.ps1 and confirm Python is installed.' }
Start-Process $url
