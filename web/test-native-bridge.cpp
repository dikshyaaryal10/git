#include <iostream>
#include <cstdlib>
#include <string>

extern "C" {
void engine_init();
int engine_set_position(const char* moves);
int engine_set_fen(const char* fen);
const char* engine_app_state();
const char* engine_best_move(int milliseconds);
}

void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    engine_init();
    std::string state = engine_app_state();
    require(state.find(";playing ;") != std::string::npos, "Initial engine state is invalid.");
    require(state.find("a2a3") != std::string::npos, "Opening legal moves are missing.");
    std::string reply = engine_best_move(250);
    require(state.find(reply) != std::string::npos, "Search returned a move outside the legal set.");

    require(engine_set_position("e2e4 e7e5 g1f3 b8c6 f1c4 g8f6"), "Move history rejected.");
    require(std::string(engine_app_state()).find("e1g1") != std::string::npos, "Castling was not generated.");
    require(engine_set_position("e2e4 a7a6 e4e5 d7d5"), "En-passant history rejected.");
    require(std::string(engine_app_state()).find("e5d6") != std::string::npos, "En passant was not generated.");
    require(engine_set_fen("7k/P7/8/8/8/8/8/7K w - - 0 1"), "Promotion position rejected.");
    state = engine_app_state();
    for (char promotion : std::string("qrbn"))
        require(state.find(std::string("a7a8") + promotion) != std::string::npos, "A promotion choice is missing.");
    require(engine_set_position("f2f3 e7e5 g2g4 d8h4"), "Mate history rejected.");
    require(std::string(engine_app_state()).find(";checkmate ;") != std::string::npos, "Checkmate was not detected.");
    std::cout << "Native bridge smoke check passed.\n";
}
