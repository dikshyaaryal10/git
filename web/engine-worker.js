importScripts('./chess-engine.js');

const glyphs = {K:'♔',Q:'♕',R:'♖',B:'♗',N:'♘',P:'♙',k:'♚',q:'♛',r:'♜',b:'♝',n:'♞',p:'♟'};
const startFen = 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1';
let wasm, setPosition, appState, bestMove;
let mode = 'computer', playerColor = 'w', moves = [], positions = [], result = null;

function stateAt(history) {
  if (!setPosition(history.join(' '))) throw new Error('Engine rejected the move history.');
  const line = appState();
  const match = line.match(/^appstate (.+?) ;([^;]+) ;(.*)$/);
  if (!match) throw new Error('The WebAssembly engine returned an invalid state.');
  const fen = match[1];
  return {fen, status:match[2], legalMoves:match[3] ? match[3].split(',') : [], turn:fen.split(' ')[1]};
}

function pieceAt(fen, square) {
  const file = square.charCodeAt(0)-97, rank = 8-Number(square[1]);
  let col = 0;
  for (const char of fen.split(' ')[0].split('/')[rank]) {
    if (char >= '1' && char <= '8') col += Number(char);
    else { if (col === file) return char; col++; }
  }
  return '.';
}

function positionKey(state) {
  const fields = state.fen.split(' ');
  let ep = fields[3];
  if (ep !== '-' && !state.legalMoves.some(move => move.slice(2,4) === ep && pieceAt(state.fen, move.slice(0,2)).toLowerCase() === 'p')) ep = '-';
  return [...fields.slice(0,3),ep].join(' ');
}

function san(move, state) {
  const from=move.slice(0,2), to=move.slice(2,4), piece=pieceAt(state.fen,from), target=pieceAt(state.fen,to);
  if (piece.toLowerCase()==='k' && Math.abs(from.charCodeAt(0)-to.charCodeAt(0))===2) return to[0]==='g'?'O-O':'O-O-O';
  const kind=piece.toUpperCase(), capture=target!=='.' || (kind==='P' && from[0]!==to[0]);
  let disambiguation='';
  if (kind!=='P') {
    const alternatives=state.legalMoves.filter(candidate=>candidate!==move && candidate.slice(2,4)===to && pieceAt(state.fen,candidate.slice(0,2)).toUpperCase()===kind).map(candidate=>candidate.slice(0,2));
    if (alternatives.length) {
      const sameFile=alternatives.some(square=>square[0]===from[0]), sameRank=alternatives.some(square=>square[1]===from[1]);
      disambiguation=sameFile&&sameRank?from:!sameFile?from[0]:from[1];
    }
  }
  let text=(kind==='P'?'':kind)+disambiguation+(capture?(kind==='P'?from[0]:'')+'x':'')+to;
  if (move.length===5) text+='='+move[4].toUpperCase();
  const after=stateAt([...moves.map(item=>item.uci),move]);
  if (after.status==='checkmate') text+='#'; else if (after.status==='check') text+='+';
  return text;
}

function push(move, before) {
  const notation=san(move,before), source=pieceAt(before.fen,move.slice(0,2));
  let captured=pieceAt(before.fen,move.slice(2,4));
  if (captured==='.' && source.toLowerCase()==='p' && move[0]!==move[2]) captured=before.turn==='w'?'p':'P';
  moves.push({uci:move,san:notation,captured:captured==='.'?null:captured});
  const after=stateAt(moves.map(item=>item.uci));
  const key=positionKey(after); positions.push(key);
  if (positions.filter(item=>item===key).length>=3) result='repetition_draw';
  else if (['checkmate','stalemate','fifty_move_draw','insufficient_material_draw'].includes(after.status)) result=after.status;
}

function view() {
  const state=stateAt(moves.map(item=>item.uci)), history=[];
  moves.forEach((move,index)=>{
    if(index%2===0) history.push({number:index/2+1,white:move.san,black:''});
    else history[history.length-1].black=move.san;
  });
  return {...state,legalMoves:result?[]:state.legalMoves,status:result||state.status,mode,playerColor,
    moves:moves.map(item=>item.uci),history,
    captured:{white:moves.filter(item=>item.captured&&item.captured===item.captured.toLowerCase()).map(item=>item.captured),black:moves.filter(item=>item.captured&&item.captured===item.captured.toUpperCase()).map(item=>item.captured)},result};
}

function newGame(nextMode='computer', color='w') {
  if(!['computer','local'].includes(nextMode)) throw new Error('Choose computer or local play.');
  if(!['w','b'].includes(color)) throw new Error('Choose White or Black.');
  mode=nextMode;playerColor=color;moves=[];positions=[positionKey({fen:startFen,legalMoves:[]})];result=null;
  wasm._engine_init();
  if(mode==='computer'&&playerColor==='b') { const before=stateAt([]), reply=bestMove(900); push(reply,before); }
  return view();
}

function play(move) {
  if(result) throw new Error('This game has ended. Start a new game to continue.');
  const before=stateAt(moves.map(item=>item.uci));
  if(!before.legalMoves.includes(move)) throw new Error('That move is not legal in this position.');
  if(mode==='computer'&&before.turn!==playerColor) throw new Error('It is the engine\'s turn.');
  push(move,before);
  if(mode==='computer'&&!result) { const engineState=stateAt(moves.map(item=>item.uci)); push(bestMove(900),engineState); }
  return view();
}

function undo() {
  if(mode==='computer'&&playerColor==='b'&&moves.length===1)return view();
  const count=mode==='computer'&&moves.length>=2?2:1;
  moves.splice(Math.max(0,moves.length-count),count);positions=[positionKey({fen:startFen,legalMoves:[]})];result=null;
  for(let i=1;i<=moves.length;i++) {
    const state=stateAt(moves.slice(0,i).map(item=>item.uci)),key=positionKey(state);positions.push(key);
    if(positions.filter(item=>item===key).length>=3)result='repetition_draw';
    else if(['checkmate','stalemate','fifty_move_draw','insufficient_material_draw'].includes(state.status))result=state.status;
  }
  return view();
}

function resign() {
  if(!result) result=stateAt(moves.map(item=>item.uci)).turn==='w'?'white_resigned':'black_resigned';
  return view();
}

createChessEngine({locateFile:path=>new URL(path,self.location.href).href}).then(module=>{
  wasm=module;
  setPosition=wasm.cwrap('engine_set_position','number',['string']);
  appState=wasm.cwrap('engine_app_state','string',[]);
  bestMove=wasm.cwrap('engine_best_move','string',['number']);
  wasm._engine_init();
  self.onmessage=event=>{
    const {id,action,payload={}}=event.data;
    try {
      let data;
      if(action==='state') data=view();
      else if(action==='new') data=newGame(payload.mode,payload.playerColor);
      else if(action==='move') data=play(payload.move);
      else if(action==='undo') data=undo();
      else if(action==='resign') data=resign();
      else throw new Error('Unknown game action.');
      self.postMessage({id,data});
    } catch(error) { self.postMessage({id,error:error.message||String(error)}); }
  };
  self.postMessage({ready:true});
}).catch(error=>self.postMessage({fatal:error.message||String(error)}));
