$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
if (-not (Get-Command em++ -ErrorAction SilentlyContinue)) {
    throw 'Emscripten is not installed. Use the GitHub Pages workflow to build the web version, or install Emscripten SDK first.'
}
$exports = '-sEXPORTED_FUNCTIONS=["_engine_init","_engine_set_position","_engine_set_fen","_engine_app_state","_engine_best_move"]'
$runtime = '-sEXPORTED_RUNTIME_METHODS=["cwrap"]'
& em++ 'web/wasm_bridge.cpp' -std=c++17 -O3 --no-entry -sWASM=1 -sMODULARIZE=1 -sEXPORT_NAME=createChessEngine -sENVIRONMENT=web,worker,node -sALLOW_MEMORY_GROWTH=1 $exports $runtime -o 'web/chess-engine.js'
if ($LASTEXITCODE -ne 0) { throw 'WebAssembly compilation failed.' }
Write-Host 'Built web/chess-engine.js and web/chess-engine.wasm'
