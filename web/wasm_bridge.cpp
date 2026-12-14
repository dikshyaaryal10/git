// WebAssembly adapter around the existing engine implementation.
// The offline UCI executable still builds from backend/chess_engine.cpp.
#define CHESS_ENGINE_EMBEDDED
#include "../backend/chess_engine.cpp"

#include <cstring>

namespace {
State webState;
char output[8192];

const char* saveOutput(const string& value) {
    const size_t count = min(value.size(), sizeof(output) - 1);
    memcpy(output, value.data(), count);
    output[count] = '\0';
    return output;
}
}

extern "C" {

void engine_init() {
    initState(webState);
}

int engine_set_position(const char* moves) {
    initState(webState);
    istringstream input(moves ? moves : "");
    string move;
    while (input >> move) {
        if (!applyUciStrict(webState, move)) return 0;
    }
    return 1;
}

int engine_set_fen(const char* fen) {
    if (!fen || !*fen) return 0;
    vector<string> history;
    handlePosition(webState, history, string("position fen ") + fen);
    return 1;
}

const char* engine_app_state() {
    return saveOutput(appState(webState));
}

const char* engine_best_move(int milliseconds) {
    SearchControl control;
    const string move = runSearchAndPrintBestmove(webState, 4,
                                                   max(50, milliseconds),
                                                   false, control);
    return saveOutput(move);
}

}
