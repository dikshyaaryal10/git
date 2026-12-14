const path = require('node:path');
const createChessEngine = require('./chess-engine.js');

function assert(condition, message) {
  if (!condition) throw new Error(message);
}

function parseState(line) {
  const match = line.match(/^appstate (.+?) ;([^;]+) ;(.*)$/);
  assert(match, `Invalid engine state: ${line}`);
  return {fen:match[1],status:match[2],legal:match[3]?match[3].split(','):[]};
}

(async () => {
  const Module = await createChessEngine({locateFile:file=>path.join(__dirname,file)});
  const setPosition=Module.cwrap('engine_set_position','number',['string']);
  const setFen=Module.cwrap('engine_set_fen','number',['string']);
  const appState=Module.cwrap('engine_app_state','string',[]);
  const bestMove=Module.cwrap('engine_best_move','string',['number']);
  Module._engine_init();

  let state=parseState(appState());
  assert(state.legal.length===20,'Opening position should have 20 legal moves.');
  const reply=bestMove(250);
  assert(state.legal.includes(reply),`Engine search returned an illegal move: ${reply}`);

  setPosition('e2e4 e7e5 g1f3 b8c6 f1c4 g8f6');
  state=parseState(appState());
  assert(state.legal.includes('e1g1'),'Castling was not generated.');
  setPosition('e2e4 a7a6 e4e5 d7d5');
  state=parseState(appState());
  assert(state.legal.includes('e5d6'),'En passant was not generated.');
  setFen('7k/P7/8/8/8/8/8/7K w - - 0 1');
  state=parseState(appState());
  for (const piece of 'qrbn') assert(state.legal.includes(`a7a8${piece}`),`Promotion to ${piece} was not generated.`);
  setPosition('f2f3 e7e5 g2g4 d8h4');
  state=parseState(appState());
  assert(state.status==='checkmate','Fool’s Mate should report checkmate.');
  console.log('WASM engine smoke check passed: opening, legal search move, castling, en passant, promotion, checkmate.');
})().catch(error=>{console.error(error);process.exitCode=1;});
