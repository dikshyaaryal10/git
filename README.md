# Boardroom Chess

A complete local chess game using the supplied C++ engine as the rules authority and computer opponent. The browser UI is plain HTML, CSS, and JavaScript; the local HTTP bridge and engine protocol client use only Python's standard library.

## Run on Windows

1. Install Python 3 and MinGW g++ and make sure both `python` and `g++` are on `PATH`.
2. To open the game in one click, double-click `Play Chess.bat`. It starts the local server if needed and opens the saved game address in your browser.
3. The game address is [http://127.0.0.1:8000](http://127.0.0.1:8000). To compile the engine when needed, run `build.ps1` first.

The server binds only to localhost. Press Ctrl+C in its terminal to stop it.

## Offline play

The complete game runs on your computer. The browser interface, Python server, and C++ engine are local, so no internet connection is needed. Start `run.ps1` before disconnecting; keep its server running while you play. After a computer restart, run the script again.

## Public WebAssembly version

The separate `web/` app calls the same C++ engine implementation compiled to WebAssembly. The engine runs in a Web Worker, so computer search does not block the board. The static website needs no Python server, and its service worker caches the app for later offline play after the first online visit.

GitHub Actions builds and smoke-checks the WebAssembly engine, then publishes the static files to GitHub Pages on every push to `main` or `master`. To enable it in a repository, open **Settings → Pages → Build and deployment**, select **GitHub Actions**, then push the project. Once its workflow succeeds, GitHub shows the public site URL in the deployment summary. The usual URL is `https://<your-github-username>.github.io/<repository-name>/`.

To build the WASM locally, install the Emscripten SDK, then run `build-web.ps1` in PowerShell. The GitHub workflow uses Emscripten 4.0.23 and runs `web/test-engine.cjs` before deployment.

The offline `backend/`, `frontend/`, `run.ps1`, and `bin/` version remain available independently from the static WebAssembly site.

## Play

Choose **New game** to play PracticeBot as White or Black, or choose a local two player match. Click a piece and a highlighted destination, or drag the piece. The board supports castling, en passant, all four promotions, check, mate, stalemate, the fifty move rule, insufficient material, and threefold repetition. Use Restart, Undo, Flip board, or Resign from the game controls.

## Engine connection

`backend/chess_engine.cpp` is the provided source with the UCI search retained and two integration changes: a Windows native worker thread supports this system's MinGW compiler, and an `appstate` extension exposes the engine's current FEN, legal UCI moves, and terminal/check status. The Python bridge sends `uci`, `isready`, `position`, `appstate`, and `go movetime` commands to the persistent engine process. The browser never invents legal moves or computer replies.
