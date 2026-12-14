#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#if defined(_WIN32) && !defined(CHESS_ENGINE_EMBEDDED)
#include <windows.h>
#endif

using namespace std;
using Clock = chrono::steady_clock;

struct Move {
    int r1, c1, r2, c2;
    char promo;       // 'q', 'r', 'b', 'n', or 0
    bool isCastle;
    bool isEnPassant;
};

struct State {
    char b[8][8];
    bool whiteTurn;
    bool wk, wq, bk, bq;
    int epR, epC;
    int halfmove;
    int fullmove;
};

static const int INF = 100000000;
static const int MATE = 9000000;

static const int PAWN_PST[8][8] = {
    { 0,  0,  0,  0,  0,  0,  0,  0},
    {50, 50, 50, 50, 50, 50, 50, 50},
    {10, 10, 20, 30, 30, 20, 10, 10},
    { 5,  5, 10, 28, 28, 10,  5,  5},
    { 0,  0,  5, 25, 25,  5,  0,  0},
    { 5, -5,-10,  0,  0,-10, -5,  5},
    { 5, 10, 10,-20,-20, 10, 10,  5},
    { 0,  0,  0,  0,  0,  0,  0,  0}
};

static const int KNIGHT_PST[8][8] = {
    {-50,-40,-30,-30,-30,-30,-40,-50},
    {-40,-20,  0,  0,  0,  0,-20,-40},
    {-30,  0, 10, 15, 15, 10,  0,-30},
    {-30,  5, 15, 20, 20, 15,  5,-30},
    {-30,  0, 15, 20, 20, 15,  0,-30},
    {-30,  5, 10, 15, 15, 10,  5,-30},
    {-40,-20,  0,  5,  5,  0,-20,-40},
    {-50,-40,-30,-30,-30,-30,-40,-50}
};

static const int BISHOP_PST[8][8] = {
    {-20,-10,-10,-10,-10,-10,-10,-20},
    {-10,  0,  0,  0,  0,  0,  0,-10},
    {-10,  0,  5, 10, 10,  5,  0,-10},
    {-10,  5,  5, 10, 10,  5,  5,-10},
    {-10,  0, 10, 10, 10, 10,  0,-10},
    {-10, 10, 10, 10, 10, 10, 10,-10},
    {-10,  5,  0,  0,  0,  0,  5,-10},
    {-20,-10,-10,-10,-10,-10,-10,-20}
};

static const int KING_PST[8][8] = {
    {-30,-40,-40,-50,-50,-40,-40,-30},
    {-30,-40,-40,-50,-50,-40,-40,-30},
    {-30,-40,-40,-50,-50,-40,-40,-30},
    {-30,-40,-40,-50,-50,-40,-40,-30},
    {-20,-30,-30,-40,-40,-30,-30,-20},
    {-10,-20,-20,-20,-20,-20,-20,-10},
    { 20, 25,  0,  0,  0,  0, 25, 20},
    { 20, 30, 10,  0,  0, 10, 30, 20}
};

struct SearchControl {
    Clock::time_point start;
    int limitMs;
    bool infinite;
    atomic<bool> abortFlag{false};
    int nodes = 0;
};

inline bool inside(int r, int c) { return r >= 0 && r < 8 && c >= 0 && c < 8; }
inline bool isW(char p) { return p >= 'A' && p <= 'Z'; }
inline bool isB(char p) { return p >= 'a' && p <= 'z'; }
inline bool friendly(char p, bool w) { return w ? isW(p) : isB(p); }
inline bool enemy(char p, bool w) { return w ? isB(p) : isW(p); }
inline char lo(char p) { return static_cast<char>(tolower(static_cast<unsigned char>(p))); }

int pieceVal(char p) {
    switch (lo(p)) {
        case 'p': return 100;
        case 'n': return 320;
        case 'b': return 330;
        case 'r': return 500;
        case 'q': return 900;
        case 'k': return 20000;
        default:  return 0;
    }
}

int pst(char p, int r, int c) {
    int pr = isW(p) ? r : (7 - r);
    switch (lo(p)) {
        case 'p': return PAWN_PST[pr][c];
        case 'n': return KNIGHT_PST[pr][c];
        case 'b': return BISHOP_PST[pr][c];
        case 'k': return KING_PST[pr][c];
        default:  return 0;
    }
}

void initState(State& s) {
    const char* rows[8] = {
        "rnbqkbnr",
        "pppppppp",
        "........",
        "........",
        "........",
        "........",
        "PPPPPPPP",
        "RNBQKBNR"
    };
    for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 8; ++c)
            s.b[r][c] = rows[r][c];
    s.whiteTurn = true;
    s.wk = s.wq = s.bk = s.bq = true;
    s.epR = s.epC = -1;
    s.halfmove = 0;
    s.fullmove = 1;
}

string boardKey(const State& s) {
    string key;
    key.reserve(75);
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) key.push_back(s.b[r][c]);
    }
    key.push_back(s.whiteTurn ? 'w' : 'b');
    key.push_back(s.wk ? 'K' : '-');
    key.push_back(s.wq ? 'Q' : '-');
    key.push_back(s.bk ? 'k' : '-');
    key.push_back(s.bq ? 'q' : '-');
    key.push_back(s.epR >= 0 ? static_cast<char>('0' + s.epR) : '-');
    key.push_back(s.epC >= 0 ? static_cast<char>('0' + s.epC) : '-');
    return key;
}

bool insufficientMaterial(const State& s) {
    int wKnights = 0, bKnights = 0;
    int wLightB = 0, wDarkB = 0, bLightB = 0, bDarkB = 0;
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            char p = s.b[r][c];
            if (p == '.' || p == 'K' || p == 'k') continue;
            if (lo(p) == 'p' || lo(p) == 'r' || lo(p) == 'q') return false;
            bool darkSquare = ((r + c) % 2) == 1;
            if (p == 'N') ++wKnights;
            else if (p == 'n') ++bKnights;
            else if (p == 'B') { if (darkSquare) ++wDarkB; else ++wLightB; }
            else if (p == 'b') { if (darkSquare) ++bDarkB; else ++bLightB; }
        }
    }
    int wMinors = wKnights + wLightB + wDarkB;
    int bMinors = bKnights + bLightB + bDarkB;
    if (wMinors == 0 && bMinors == 0) return true;
    if ((wMinors == 1 && bMinors == 0) || (bMinors == 1 && wMinors == 0)) return true;
    if (wMinors == 1 && bMinors == 1 && wKnights == 0 && bKnights == 0) {
        bool wUsesDark = (wDarkB > 0);
        bool bUsesDark = (bDarkB > 0);
        if (wUsesDark == bUsesDark) return true;
    }
    return false;
}

bool squareAttacked(const State& s, int tr, int tc, bool byWhite) {
    int pr = byWhite ? (tr + 1) : (tr - 1);
    char ep = byWhite ? 'P' : 'p';
    for (int dc : {-1, 1}) {
        int pc = tc + dc;
        if (inside(pr, pc) && s.b[pr][pc] == ep) return true;
    }

    char en = byWhite ? 'N' : 'n';
    const int kr[8] = {-2,-2,-1,-1,1,1,2,2};
    const int kc[8] = {-1,1,-2,2,-2,2,-1,1};
    for (int i = 0; i < 8; ++i) {
        int nr = tr + kr[i], nc = tc + kc[i];
        if (inside(nr, nc) && s.b[nr][nc] == en) return true;
    }

    char ek = byWhite ? 'K' : 'k';
    for (int dr = -1; dr <= 1; ++dr) {
        for (int dc = -1; dc <= 1; ++dc) {
            if (dr == 0 && dc == 0) continue;
            int nr = tr + dr, nc = tc + dc;
            if (inside(nr, nc) && s.b[nr][nc] == ek) return true;
        }
    }

    char eb = byWhite ? 'B' : 'b';
    char eq = byWhite ? 'Q' : 'q';
    const int ddr[4] = {-1,-1,1,1};
    const int ddc[4] = {-1,1,-1,1};
    for (int d = 0; d < 4; ++d) {
        int nr = tr + ddr[d], nc = tc + ddc[d];
        while (inside(nr, nc)) {
            char occ = s.b[nr][nc];
            if (occ != '.') {
                if (occ == eb || occ == eq) return true;
                break;
            }
            nr += ddr[d];
            nc += ddc[d];
        }
    }

    char er = byWhite ? 'R' : 'r';
    const int odr[4] = {-1,1,0,0};
    const int odc[4] = {0,0,-1,1};
    for (int d = 0; d < 4; ++d) {
        int nr = tr + odr[d], nc = tc + odc[d];
        while (inside(nr, nc)) {
            char occ = s.b[nr][nc];
            if (occ != '.') {
                if (occ == er || occ == eq) return true;
                break;
            }
            nr += odr[d];
            nc += odc[d];
        }
    }

    return false;
}

bool inCheck(const State& s, bool whiteSide) {
    char k = whiteSide ? 'K' : 'k';
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            if (s.b[r][c] == k) {
                return squareAttacked(s, r, c, !whiteSide);
            }
        }
    }
    return true;
}

void applyMove(State& s, const Move& m) {
    char p = s.b[m.r1][m.c1];
    char cap = s.b[m.r2][m.c2];
    bool w = isW(p);
    bool isPawnMove = (lo(p) == 'p');
    bool isCapture = (cap != '.') || m.isEnPassant;

    s.b[m.r2][m.c2] = p;
    s.b[m.r1][m.c1] = '.';

    if (m.isEnPassant) {
        int capRow = w ? (m.r2 + 1) : (m.r2 - 1);
        s.b[capRow][m.c2] = '.';
    }

    if (m.isCastle || (lo(p) == 'k' && m.r1 == m.r2 && abs(m.c2 - m.c1) == 2)) {
        int row = w ? 7 : 0;
        if (m.c2 == 6) {
            s.b[row][5] = s.b[row][7];
            s.b[row][7] = '.';
        } else if (m.c2 == 2) {
            s.b[row][3] = s.b[row][0];
            s.b[row][0] = '.';
        }
    }

    if (isPawnMove && (m.r2 == 0 || m.r2 == 7)) {
        char pr = m.promo ? lo(m.promo) : 'q';
        if (pr != 'q' && pr != 'r' && pr != 'b' && pr != 'n') pr = 'q';
        s.b[m.r2][m.c2] = w ? static_cast<char>(toupper(static_cast<unsigned char>(pr))) : pr;
    }

    if (p == 'K') { s.wk = false; s.wq = false; }
    if (p == 'k') { s.bk = false; s.bq = false; }
    if ((m.r1 == 7 && m.c1 == 0) || (m.r2 == 7 && m.c2 == 0)) s.wq = false;
    if ((m.r1 == 7 && m.c1 == 7) || (m.r2 == 7 && m.c2 == 7)) s.wk = false;
    if ((m.r1 == 0 && m.c1 == 0) || (m.r2 == 0 && m.c2 == 0)) s.bq = false;
    if ((m.r1 == 0 && m.c1 == 7) || (m.r2 == 0 && m.c2 == 7)) s.bk = false;

    s.epR = -1;
    s.epC = -1;
    if (isPawnMove && abs(m.r2 - m.r1) == 2) {
        s.epR = (m.r1 + m.r2) / 2;
        s.epC = m.c1;
    }

    if (isPawnMove || isCapture) s.halfmove = 0;
    else ++s.halfmove;

    if (!w) ++s.fullmove;
    s.whiteTurn = !s.whiteTurn;
}

void addSlideMoves(const State& s, int r, int c, bool w,
                   const int dr[], const int dc[], int dirs,
                   vector<Move>& out, bool capturesOnly) {
    for (int d = 0; d < dirs; ++d) {
        int nr = r + dr[d], nc = c + dc[d];
        while (inside(nr, nc)) {
            char occ = s.b[nr][nc];
            if (occ == '.') {
                if (!capturesOnly) out.push_back({r, c, nr, nc, 0, false, false});
            } else {
                if (enemy(occ, w)) out.push_back({r, c, nr, nc, 0, false, false});
                break;
            }
            nr += dr[d];
            nc += dc[d];
        }
    }
}

void pushPromotions(vector<Move>& out, int r1, int c1, int r2, int c2, bool isEp) {
    for (char pr : {'q', 'r', 'b', 'n'}) {
        out.push_back({r1, c1, r2, c2, pr, false, isEp});
    }
}

void generatePseudoLegal(const State& s, vector<Move>& out, bool capturesOnly = false) {
    out.clear();
    bool w = s.whiteTurn;

    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            char p = s.b[r][c];
            if (!friendly(p, w)) continue;
            char t = lo(p);

            if (t == 'p') {
                int dir = w ? -1 : 1, startR = w ? 6 : 1, promoR = w ? 0 : 7;
                int nr = r + dir;
                if (!capturesOnly && inside(nr, c) && s.b[nr][c] == '.') {
                    if (nr == promoR) {
                        pushPromotions(out, r, c, nr, c, false);
                    } else {
                        out.push_back({r, c, nr, c, 0, false, false});
                        int nr2 = r + 2 * dir;
                        if (r == startR && inside(nr2, c) && s.b[nr2][c] == '.') {
                            out.push_back({r, c, nr2, c, 0, false, false});
                        }
                    }
                }
                for (int dc : {-1, 1}) {
                    int nc = c + dc;
                    if (!inside(nr, nc)) continue;
                    if (enemy(s.b[nr][nc], w)) {
                        if (nr == promoR) pushPromotions(out, r, c, nr, nc, false);
                        else out.push_back({r, c, nr, nc, 0, false, false});
                    } else if (nr == s.epR && nc == s.epC) {
                        out.push_back({r, c, nr, nc, 0, false, true});
                    }
                }
            } else if (t == 'n') {
                const int dr[8] = {-2,-2,-1,-1,1,1,2,2}, dc[8] = {-1,1,-2,2,-2,2,-1,1};
                for (int i = 0; i < 8; ++i) {
                    int nr = r + dr[i], nc = c + dc[i];
                    if (!inside(nr, nc)) continue;
                    char occ = s.b[nr][nc];
                    if (enemy(occ, w) || (!capturesOnly && occ == '.')) {
                        out.push_back({r, c, nr, nc, 0, false, false});
                    }
                }
            } else if (t == 'b') {
                const int dr[4] = {-1,-1,1,1}, dc[4] = {-1,1,-1,1};
                addSlideMoves(s, r, c, w, dr, dc, 4, out, capturesOnly);
            } else if (t == 'r') {
                const int dr[4] = {-1,1,0,0}, dc[4] = {0,0,-1,1};
                addSlideMoves(s, r, c, w, dr, dc, 4, out, capturesOnly);
            } else if (t == 'q') {
                const int dr[8] = {-1,-1,-1,0,0,1,1,1}, dc[8] = {-1,0,1,-1,1,-1,0,1};
                addSlideMoves(s, r, c, w, dr, dc, 8, out, capturesOnly);
            } else if (t == 'k') {
                const int dr[8] = {-1,-1,-1,0,0,1,1,1}, dc[8] = {-1,0,1,-1,1,-1,0,1};
                for (int i = 0; i < 8; ++i) {
                    int nr = r + dr[i], nc = c + dc[i];
                    if (!inside(nr, nc)) continue;
                    char occ = s.b[nr][nc];
                    if (enemy(occ, w) || (!capturesOnly && occ == '.')) {
                        out.push_back({r, c, nr, nc, 0, false, false});
                    }
                }
                if (!capturesOnly) {
                    int row = w ? 7 : 0;
                    char kc = w ? 'K' : 'k', rc = w ? 'R' : 'r';
                    if (r == row && c == 4 && s.b[row][4] == kc) {
                        bool ks = w ? s.wk : s.bk;
                        bool qs = w ? s.wq : s.bq;
                        if (ks && s.b[row][5] == '.' && s.b[row][6] == '.' &&
                            s.b[row][7] == rc &&
                            !squareAttacked(s, row, 4, !w) &&
                            !squareAttacked(s, row, 5, !w) &&
                            !squareAttacked(s, row, 6, !w)) {
                            out.push_back({row, 4, row, 6, 0, true, false});
                        }
                        if (qs && s.b[row][3] == '.' && s.b[row][2] == '.' &&
                            s.b[row][1] == '.' && s.b[row][0] == rc &&
                            !squareAttacked(s, row, 4, !w) &&
                            !squareAttacked(s, row, 3, !w) &&
                            !squareAttacked(s, row, 2, !w)) {
                            out.push_back({row, 4, row, 2, 0, true, false});
                        }
                    }
                }
            }
        }
    }
}

void generateLegal(const State& s, vector<Move>& legal, bool capturesOnly = false) {
    legal.clear();
    vector<Move> pseudo;
    generatePseudoLegal(s, pseudo, capturesOnly);
    bool moverWhite = s.whiteTurn;
    for (const auto& m : pseudo) {
        State nxt = s;
        applyMove(nxt, m);
        if (!inCheck(nxt, moverWhite)) legal.push_back(m);
    }
}

string toUci(const Move& m) {
    string out;
    out.push_back(static_cast<char>('a' + m.c1));
    out.push_back(static_cast<char>('0' + (8 - m.r1)));
    out.push_back(static_cast<char>('a' + m.c2));
    out.push_back(static_cast<char>('0' + (8 - m.r2)));
    if (m.promo) out.push_back(lo(m.promo));
    return out;
}

bool applyUciStrict(State& s, const string& token) {
    if (token.size() < 4) return false;
    int c1 = token[0] - 'a', r1 = 8 - (token[1] - '0');
    int c2 = token[2] - 'a', r2 = 8 - (token[3] - '0');
    char pr = (token.size() >= 5) ? lo(token[4]) : 0;
    if (!inside(r1, c1) || !inside(r2, c2)) return false;

    vector<Move> legal;
    generateLegal(s, legal);
    for (const auto& m : legal) {
        if (m.r1 == r1 && m.c1 == c1 && m.r2 == r2 && m.c2 == c2) {
            if (!m.promo || m.promo == pr || (pr == 0 && m.promo == 'q')) {
                applyMove(s, m);
                return true;
            }
        }
    }
    return false;
}

int evaluate(const State& s) {
    if (insufficientMaterial(s)) return 0;
    int score = 0;
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            char p = s.b[r][c];
            if (p == '.') continue;
            int v = pieceVal(p) + pst(p, r, c);
            if (p == 'K' && r == 7 && (s.b[6][6] == '.' || s.b[6][7] == '.')) v += 15;
            if (p == 'k' && r == 0 && (s.b[1][6] == '.' || s.b[1][7] == '.')) v += 15;
            score += isW(p) ? v : -v;
        }
    }
    return s.whiteTurn ? score : -score;
}

int moveOrder(const State& s, const Move& m) {
    char cap = s.b[m.r2][m.c2];
    char mv = s.b[m.r1][m.c1];
    int sc = 0;
    if (cap != '.') sc += 10 * pieceVal(cap) - pieceVal(mv);
    else if (m.isEnPassant) sc += 100;
    if (m.promo) sc += pieceVal(m.promo);
    if (m.isCastle) sc += 60;
    return sc;
}

bool shouldStop(SearchControl& sc) {
    if (sc.abortFlag.load()) return true;
    if (!sc.infinite && ((++sc.nodes & 1023) == 0)) {
        auto ms = chrono::duration_cast<chrono::milliseconds>(Clock::now() - sc.start).count();
        if (ms >= sc.limitMs) sc.abortFlag.store(true);
    }
    return sc.abortFlag.load();
}

int quiesce(State& s, int alpha, int beta, SearchControl& sc, int qd = 0) {
    if (shouldStop(sc)) return evaluate(s);
    int standPat = evaluate(s);
    if (standPat >= beta) return beta;
    if (standPat > alpha) alpha = standPat;
    if (qd >= 4) return standPat;

    vector<Move> caps;
    generateLegal(s, caps, true);
    sort(caps.begin(), caps.end(), [&](const Move& a, const Move& b) {
        return moveOrder(s, a) > moveOrder(s, b);
    });

    for (const auto& m : caps) {
        State nxt = s;
        applyMove(nxt, m);
        int val = -quiesce(nxt, -beta, -alpha, sc, qd + 1);
        if (sc.abortFlag.load()) return alpha;
        if (val >= beta) return beta;
        if (val > alpha) alpha = val;
    }
    return alpha;
}

int alphaBeta(State& s, int depth, int alpha, int beta, SearchControl& sc, int ply) {
    if (shouldStop(sc)) return evaluate(s);
    if (s.halfmove >= 100 || insufficientMaterial(s)) return 0;
    if (depth <= 0) return quiesce(s, alpha, beta, sc);

    vector<Move> mvs;
    generateLegal(s, mvs);
    if (mvs.empty()) {
        // Explicit checkmate vs stalemate distinction
        if (inCheck(s, s.whiteTurn)) return -MATE + ply;
        return 0;
    }

    sort(mvs.begin(), mvs.end(), [&](const Move& a, const Move& b) {
        return moveOrder(s, a) > moveOrder(s, b);
    });

    int best = -INF;
    for (const auto& m : mvs) {
        State nxt = s;
        applyMove(nxt, m);
        int val = -alphaBeta(nxt, depth - 1, -beta, -alpha, sc, ply + 1);
        if (sc.abortFlag.load() && ply > 0) return (best == -INF) ? 0 : best;
        if (val > best) best = val;
        if (val > alpha) alpha = val;
        if (alpha >= beta) break;
    }
    return best;
}

string runSearchAndPrintBestmove(State s, int maxDepth, int limitMs, bool infinite, SearchControl& sc) {
    vector<Move> legal;
    generateLegal(s, legal);
    if (legal.empty()) {
        cerr << (inCheck(s, s.whiteTurn) ? "info position is checkmate\n" : "info position is stalemate\n");
        return "0000";
    }

    sort(legal.begin(), legal.end(), [&](const Move& a, const Move& b) {
        return moveOrder(s, a) > moveOrder(s, b);
    });

    Move best = legal[0];
    sc.start = Clock::now();
    sc.limitMs = max(50, limitMs);
    sc.infinite = infinite;
    sc.abortFlag.store(false);
    sc.nodes = 0;

    int depthCap = infinite ? 64 : maxDepth;
    for (int d = 1; d <= depthCap; ++d) {
        Move iterBest = legal[0];
        int bestSc = -INF, alpha = -INF, beta = INF;
        bool completed = true;

        for (const auto& m : legal) {
            State nxt = s;
            applyMove(nxt, m);
            int val = -alphaBeta(nxt, d - 1, -beta, -alpha, sc, 1);
            if (sc.abortFlag.load() && d > 1) {
                completed = false;
                break;
            }
            if (val > bestSc) {
                bestSc = val;
                iterBest = m;
            }
            if (val > alpha) alpha = val;
        }

        if (completed || d == 1) best = iterBest;
        if (sc.abortFlag.load()) break;
    }

    return toUci(best);
}

void handlePosition(State& s, vector<string>& history, const string& line) {
    initState(s);
    history.clear();
    istringstream iss(line);
    string tok;
    iss >> tok;
    if (!(iss >> tok)) return;

    if (tok == "startpos") {
        history.push_back(boardKey(s));
        if (iss >> tok && tok == "moves") {
            string mv;
            while (iss >> mv) {
                if (!applyUciStrict(s, mv)) break;
                history.push_back(boardKey(s));
            }
        }
    } else if (tok == "fen") {
        for (int r = 0; r < 8; ++r)
            for (int c = 0; c < 8; ++c) s.b[r][c] = '.';
        string bPart, tPart, cPart, ePart;
        int hm = 0, fm = 1;
        if (iss >> bPart) {
            int r = 0, c = 0;
            for (char ch : bPart) {
                if (ch == '/') { ++r; c = 0; }
                else if (ch >= '1' && ch <= '8') c += (ch - '0');
                else if (inside(r, c)) s.b[r][c++] = ch;
            }
        }
        s.whiteTurn = (iss >> tPart) ? (tPart == "w") : true;
        s.wk = s.wq = s.bk = s.bq = false;
        if (iss >> cPart && cPart != "-") {
            for (char ch : cPart) {
                if (ch == 'K') s.wk = true;
                else if (ch == 'Q') s.wq = true;
                else if (ch == 'k') s.bk = true;
                else if (ch == 'q') s.bq = true;
            }
        }
        s.epR = -1;
        s.epC = -1;
        if (iss >> ePart && ePart.size() >= 2 && ePart != "-") {
            int ec = ePart[0] - 'a';
            int er = 8 - (ePart[1] - '0');
            if (inside(er, ec)) {
                s.epR = er;
                s.epC = ec;
            }
        }
        if (iss >> hm) s.halfmove = max(0, hm);
        if (iss >> fm) s.fullmove = max(1, fm);

        history.push_back(boardKey(s));
        while (iss >> tok) {
            if (tok == "moves") {
                string mv;
                while (iss >> mv) {
                    if (!applyUciStrict(s, mv)) break;
                    history.push_back(boardKey(s));
                }
                break;
            }
        }
    }
}

string toFen(const State& s) {
    string out;
    for (int r = 0; r < 8; ++r) {
        int empty = 0;
        for (int c = 0; c < 8; ++c) {
            char p = s.b[r][c];
            if (p == '.') ++empty;
            else {
                if (empty) { out += static_cast<char>('0' + empty); empty = 0; }
                out += p;
            }
        }
        if (empty) out += static_cast<char>('0' + empty);
        if (r != 7) out += '/';
    }
    out += s.whiteTurn ? " w " : " b ";
    string rights;
    if (s.wk) rights += 'K'; if (s.wq) rights += 'Q';
    if (s.bk) rights += 'k'; if (s.bq) rights += 'q';
    out += rights.empty() ? "- " : rights + " ";
    if (s.epR >= 0) {
        out += static_cast<char>('a' + s.epC);
        out += static_cast<char>('0' + (8 - s.epR));
    } else out += '-';
    out += " " + to_string(s.halfmove) + " " + to_string(s.fullmove);
    return out;
}

string appState(const State& s) {
    vector<Move> legal;
    generateLegal(s, legal);
    string status = "playing";
    if (legal.empty()) status = inCheck(s, s.whiteTurn) ? "checkmate" : "stalemate";
    else if (s.halfmove >= 100) status = "fifty_move_draw";
    else if (insufficientMaterial(s)) status = "insufficient_material_draw";
    else if (inCheck(s, s.whiteTurn)) status = "check";
    string out = "appstate " + toFen(s) + " ;" + status + " ;";
    for (size_t i = 0; i < legal.size(); ++i) {
        if (i) out += ',';
        out += toUci(legal[i]);
    }
    return out;
}

#if defined(_WIN32) && !defined(CHESS_ENGINE_EMBEDDED)
struct WorkerArgs {
    State snapshot;
    int depth;
    int limit;
    bool infinite;
    SearchControl* control;
    atomic<bool>* searching;
};

DWORD WINAPI searchWorker(LPVOID raw) {
    WorkerArgs* args = static_cast<WorkerArgs*>(raw);
    string bm = runSearchAndPrintBestmove(args->snapshot, args->depth,
                                          args->limit, args->infinite,
                                          *args->control);
    cout << "bestmove " << bm << "\n" << flush;
    args->searching->store(false);
    delete args;
    return 0;
}
#endif

#if !defined(CHESS_ENGINE_EMBEDDED)
int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    State s;
    initState(s);
    vector<string> history;
    history.push_back(boardKey(s));

    SearchControl sc;
    HANDLE worker = nullptr;
    atomic<bool> searching{false};

    auto joinWorker = [&]() {
        if (worker) {
            WaitForSingleObject(worker, INFINITE);
            CloseHandle(worker);
            worker = nullptr;
        }
        searching.store(false);
    };

    string line;
    while (getline(cin, line)) {
        if (line.empty()) continue;

        if (line == "uci") {
            cout << "id name PracticeBot\nid author Practice\nuciok\n" << flush;
        } else if (line == "isready") {
            joinWorker();
            cout << "readyok\n" << flush;
        } else if (line == "ucinewgame") {
            sc.abortFlag.store(true);
            joinWorker();
            initState(s);
            history.clear();
            history.push_back(boardKey(s));
        } else if (line.rfind("setoption", 0) == 0) {
            // Accepted without crashing
        } else if (line.rfind("position", 0) == 0) {
            sc.abortFlag.store(true);
            joinWorker();
            handlePosition(s, history, line);
        } else if (line == "appstate") {
            cout << appState(s) << "\n" << flush;
        } else if (line.rfind("go", 0) == 0) {
            sc.abortFlag.store(true);
            joinWorker();

            int depth = 4, limit = 300, wt = -1, bt = -1, winc = 0, binc = 0;
            bool infinite = false;

            istringstream gss(line);
            string tok;
            gss >> tok;
            while (gss >> tok) {
                if (tok == "infinite") {
                    infinite = true;
                } else {
                    int v;
                    if (tok == "depth" && (gss >> v)) depth = max(1, min(v, 6));
                    else if (tok == "movetime" && (gss >> v)) limit = max(50, v - 25);
                    else if (tok == "wtime" && (gss >> v)) wt = v;
                    else if (tok == "btime" && (gss >> v)) bt = v;
                    else if (tok == "winc" && (gss >> v)) winc = max(0, v);
                    else if (tok == "binc" && (gss >> v)) binc = max(0, v);
                }
            }

            int rem = s.whiteTurn ? wt : bt;
            int inc = s.whiteTurn ? winc : binc;
            if (rem > 0) {
                int budget = (rem / 30) + (inc / 2);
                limit = max(50, min(budget, max(60, rem - 100)));
            }

            searching.store(true);
            State snap = s;
            WorkerArgs* args = new WorkerArgs{snap, depth, limit, infinite, &sc, &searching};
            worker = CreateThread(nullptr, 0, searchWorker, args, 0, nullptr);
            if (!worker) {
                delete args;
                searching.store(false);
                cout << "bestmove 0000\n" << flush;
            }
        } else if (line == "stop") {
            sc.abortFlag.store(true);
            joinWorker();
        } else if (line == "quit") {
            sc.abortFlag.store(true);
            joinWorker();
            break;
        }
    }

    sc.abortFlag.store(true);
    joinWorker();
    return 0;
}
#endif

