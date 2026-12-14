"""Small local HTTP bridge between the chess UI and the supplied UCI engine."""
from __future__ import annotations

import json
import os
import subprocess
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlparse

ROOT = Path(__file__).resolve().parents[1]
FRONTEND = ROOT / "frontend"
ENGINE_PATH = ROOT / "bin" / "chess_engine.exe"
ENGINE_LOCK = threading.RLock()
START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
PIECE_GLYPHS = {
    "K": "♔", "Q": "♕", "R": "♖", "B": "♗", "N": "♘", "P": "♙",
    "k": "♚", "q": "♛", "r": "♜", "b": "♝", "n": "♞", "p": "♟",
}


class Engine:
    def __init__(self) -> None:
        if not ENGINE_PATH.exists():
            raise RuntimeError(f"Engine binary not found: {ENGINE_PATH}. Run build.ps1 first.")
        self.process = subprocess.Popen(
            [str(ENGINE_PATH)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL, text=True, encoding="utf-8", bufsize=1,
        )
        self.write("uci")
        self.read_until("uciok")
        self.write("isready")
        self.read_until("readyok")

    def write(self, line: str) -> None:
        assert self.process.stdin is not None
        self.process.stdin.write(line + "\n")
        self.process.stdin.flush()

    def read_until(self, token: str) -> str:
        assert self.process.stdout is not None
        while True:
            line = self.process.stdout.readline()
            if not line:
                raise RuntimeError("The chess engine stopped unexpectedly.")
            line = line.strip()
            if line.startswith(token):
                return line

    def state(self, moves: list[str]) -> dict:
        with ENGINE_LOCK:
            self.write("position startpos" + (" moves " + " ".join(moves) if moves else ""))
            self.write("appstate")
            line = self.read_until("appstate ")
        fen, status, legal = line[len("appstate "):].split(" ;", 2)
        return {
            "fen": fen,
            "status": status,
            "legalMoves": legal.split(",") if legal else [],
            "turn": fen.split()[1],
        }

    def best_move(self, moves: list[str]) -> str:
        with ENGINE_LOCK:
            self.write("position startpos" + (" moves " + " ".join(moves) if moves else ""))
            self.write("go movetime 900")
            line = self.read_until("bestmove ")
        move = line.split()[1]
        if move == "0000":
            raise RuntimeError("The engine has no legal move in this position.")
        return move

    def close(self) -> None:
        if self.process.poll() is None:
            self.write("quit")
            self.process.wait(timeout=2)


class Game:
    def __init__(self) -> None:
        self.engine = Engine()
        self.new("computer", "w")

    def new(self, mode: str = "computer", player_color: str = "w") -> dict:
        if mode not in ("computer", "local"):
            raise ValueError("Choose computer or local play.")
        if player_color not in ("w", "b"):
            raise ValueError("Choose White or Black.")
        with ENGINE_LOCK:
            self.engine.write("ucinewgame")
        self.mode = mode
        self.player_color = player_color
        self.moves: list[dict] = []
        self.result: str | None = None
        self.positions = [START_FEN.split()[:3] + ["-"]]
        if mode == "computer" and player_color == "b":
            state = self.engine.state([])
            move = self.engine.best_move([])
            self._push(move, state)
        return self.view()

    @staticmethod
    def _piece_at(fen: str, square: str) -> str:
        files = ord(square[0]) - ord("a")
        rank = 8 - int(square[1])
        board = fen.split()[0].split("/")[rank]
        col = 0
        for char in board:
            if char.isdigit():
                col += int(char)
            else:
                if col == files:
                    return char
                col += 1
        return "."

    def _san(self, uci: str, state: dict) -> str:
        src, dst = uci[:2], uci[2:4]
        piece = self._piece_at(state["fen"], src)
        target = self._piece_at(state["fen"], dst)
        if piece.lower() == "k" and abs(ord(src[0]) - ord(dst[0])) == 2:
            san = "O-O" if dst[0] == "g" else "O-O-O"
        else:
            kind = piece.upper()
            capture = target != "." or (kind == "P" and src[0] != dst[0])
            disambiguation = ""
            if kind != "P":
                competitors = []
                for candidate in state["legalMoves"]:
                    if candidate == uci or candidate[2:4] != dst:
                        continue
                    if self._piece_at(state["fen"], candidate[:2]).upper() == kind:
                        competitors.append(candidate[:2])
                if competitors:
                    same_file = any(square[0] == src[0] for square in competitors)
                    same_rank = any(square[1] == src[1] for square in competitors)
                    disambiguation = src if same_file and same_rank else src[0] if not same_file else src[1]
            san = ("" if kind == "P" else kind) + disambiguation
            if capture:
                if kind == "P":
                    san += src[0]
                san += "x"
            san += dst
            if len(uci) == 5:
                san += "=" + uci[4].upper()
        after = self.engine.state([m["uci"] for m in self.moves] + [uci])
        if after["status"] == "checkmate":
            san += "#"
        elif after["status"] == "check":
            san += "+"
        return san

    def _push(self, uci: str, before: dict) -> None:
        san = self._san(uci, before)
        captured = self._piece_at(before["fen"], uci[2:4])
        if captured == "." and self._piece_at(before["fen"], uci[:2]).lower() == "p" and uci[0] != uci[2]:
            captured = "p" if before["turn"] == "w" else "P"
        self.moves.append({"uci": uci, "san": san, "captured": captured if captured != "." else None})
        after = self.engine.state([m["uci"] for m in self.moves])
        self.positions.append(self._position_key(after))
        counts = sum(1 for pos in self.positions if pos == self.positions[-1])
        if counts >= 3:
            self.result = "repetition_draw"
        elif after["status"] in ("checkmate", "stalemate", "fifty_move_draw", "insufficient_material_draw"):
            self.result = after["status"]

    @staticmethod
    def _position_key(state: dict) -> list[str]:
        fields = state["fen"].split()
        ep = fields[3]
        if ep != "-" and not any(
            move[2:4] == ep and Game._piece_at(state["fen"], move[:2]).lower() == "p"
            for move in state["legalMoves"]
        ):
            ep = "-"
        return fields[:3] + [ep]

    def play(self, uci: str) -> dict:
        if self.result:
            raise ValueError("This game has ended. Start a new game to continue.")
        state = self.engine.state([m["uci"] for m in self.moves])
        if uci not in state["legalMoves"]:
            raise ValueError("That move is not legal in this position.")
        if self.mode == "computer" and state["turn"] != self.player_color:
            raise ValueError("It is the engine's turn.")
        self._push(uci, state)
        if self.mode == "computer" and not self.result:
            state = self.engine.state([m["uci"] for m in self.moves])
            response = self.engine.best_move([m["uci"] for m in self.moves])
            self._push(response, state)
        return self.view()

    def undo(self) -> dict:
        if self.mode == "computer" and self.player_color == "b" and len(self.moves) == 1:
            return self.view()
        count = 2 if self.mode == "computer" and len(self.moves) >= 2 else 1
        del self.moves[max(0, len(self.moves) - count):]
        self.positions = [START_FEN.split()[:3] + ["-"]]
        self.result = None
        for i in range(1, len(self.moves) + 1):
            state = self.engine.state([m["uci"] for m in self.moves[:i]])
            self.positions.append(self._position_key(state))
            counts = sum(1 for pos in self.positions if pos == self.positions[-1])
            if counts >= 3:
                self.result = "repetition_draw"
            elif state["status"] in ("checkmate", "stalemate", "fifty_move_draw", "insufficient_material_draw"):
                self.result = state["status"]
        return self.view()

    def resign(self) -> dict:
        if not self.result:
            state = self.engine.state([m["uci"] for m in self.moves])
            self.result = "white_resigned" if state["turn"] == "w" else "black_resigned"
        return self.view()

    def view(self) -> dict:
        state = self.engine.state([m["uci"] for m in self.moves])
        status = self.result or state["status"]
        white_taken = [m["captured"] for m in self.moves if m["captured"] and m["captured"].islower()]
        black_taken = [m["captured"] for m in self.moves if m["captured"] and m["captured"].isupper()]
        san_history = []
        for index, move in enumerate(self.moves):
            if index % 2 == 0:
                san_history.append({"number": index // 2 + 1, "white": move["san"], "black": ""})
            else:
                san_history[-1]["black"] = move["san"]
        return {
            **state,
            "legalMoves": [] if self.result else state["legalMoves"],
            "status": status,
            "mode": self.mode,
            "playerColor": self.player_color,
            "moves": [m["uci"] for m in self.moves],
            "history": san_history,
            "captured": {"white": white_taken, "black": black_taken},
            "result": self.result,
        }


GAME = Game()
GAME_LOCK = threading.RLock()


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_args) -> None:
        pass

    def _send(self, status: int, data: bytes, content_type: str) -> None:
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def _json(self, status: int, payload: dict) -> None:
        self._send(status, json.dumps(payload).encode(), "application/json; charset=utf-8")

    def do_GET(self) -> None:
        path = urlparse(self.path).path
        if path == "/api/state":
            with GAME_LOCK:
                self._json(200, GAME.view())
            return
        file_name = "index.html" if path == "/" else path.lstrip("/")
        file_path = (FRONTEND / file_name).resolve()
        if FRONTEND.resolve() not in file_path.parents or not file_path.is_file():
            self._send(404, b"Not found", "text/plain")
            return
        kind = {".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8", ".js": "text/javascript; charset=utf-8"}.get(file_path.suffix, "application/octet-stream")
        self._send(200, file_path.read_bytes(), kind)

    def do_POST(self) -> None:
        try:
            size = int(self.headers.get("Content-Length", "0"))
            data = json.loads(self.rfile.read(size) or b"{}")
            path = urlparse(self.path).path
            with GAME_LOCK:
                if path == "/api/new":
                    response = GAME.new(data.get("mode", "computer"), data.get("playerColor", "w"))
                elif path == "/api/move":
                    response = GAME.play(data.get("move", ""))
                elif path == "/api/undo":
                    response = GAME.undo()
                elif path == "/api/resign":
                    response = GAME.resign()
                else:
                    self._json(404, {"error": "Unknown action."})
                    return
            self._json(200, response)
        except (ValueError, json.JSONDecodeError) as exc:
            self._json(400, {"error": str(exc)})
        except Exception as exc:
            self._json(500, {"error": str(exc)})


if __name__ == "__main__":
    server = ThreadingHTTPServer(("127.0.0.1", int(os.environ.get("CHESS_PORT", "8000"))), Handler)
    print("Chess app ready at http://127.0.0.1:8000")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        GAME.engine.close()
        server.server_close()
