#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

command -v em++ >/dev/null 2>&1 || { echo "Emscripten is required (em++ not found)." >&2; exit 1; }
em++ web/wasm_bridge.cpp \
  -std=c++17 -O3 --no-entry \
  -sWASM=1 -sMODULARIZE=1 -sEXPORT_NAME=createChessEngine \
  -sENVIRONMENT=web,worker,node -sALLOW_MEMORY_GROWTH=1 \
  -sEXPORTED_FUNCTIONS='["_engine_init","_engine_set_position","_engine_set_fen","_engine_app_state","_engine_best_move"]' \
  -sEXPORTED_RUNTIME_METHODS='["cwrap"]' \
  -o web/chess-engine.js
