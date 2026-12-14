const glyphs = {K:'♔',Q:'♕',R:'♖',B:'♗',N:'♘',P:'♙',k:'♚',q:'♛',r:'♜',b:'♝',n:'♞',p:'♟'};
const values = {p:1,n:3,b:3,r:5,q:9,k:0};
const boardEl = document.querySelector('#board');
const overlay = document.querySelector('#thinking-overlay');
const dialog = document.querySelector('#new-game-dialog');
const promotionDialog = document.querySelector('#promotion-dialog');
let game = null, selected = null, flipped = false, busy = false, toastTimer;
const engineWorker = new Worker('./engine-worker.js');
let requestId = 0;
const pending = new Map();

function request(action, payload = {}) {
  return new Promise((resolve,reject)=>{
    const id=++requestId;pending.set(id,{resolve,reject});engineWorker.postMessage({id,action,payload});
  });
}
engineWorker.onmessage=({data})=>{
  if(data.ready)return;
  if(data.fatal){showToast(`Chess engine failed to load: ${data.fatal}`);return;}
  const waiter=pending.get(data.id);if(!waiter)return;pending.delete(data.id);
  if(data.error)waiter.reject(new Error(data.error));else waiter.resolve(data.data);
};
engineWorker.onerror=event=>showToast(`Chess engine worker error: ${event.message}`);
function showToast(message) {
  const el = document.querySelector('#toast'); el.textContent = message; el.classList.add('visible');
  clearTimeout(toastTimer); toastTimer = setTimeout(() => el.classList.remove('visible'), 2600);
}
function parseBoard(fen) {
  const rows = fen.split(' ')[0].split('/');
  return rows.map(row => [...row].flatMap(ch => ch >= '1' && ch <= '8' ? Array(Number(ch)).fill('.') : [ch]));
}
function sideToMove() { return game?.turn || 'w'; }
function canMove() { return !!game && !busy && !game.result && (game.mode === 'local' || game.turn === game.playerColor); }
function legalFrom(square) { return (game?.legalMoves || []).filter(move => move.slice(0,2) === square); }
function squareHasPiece(square) {
  const file = square.charCodeAt(0)-97, row = 8-Number(square[1]);
  return parseBoard(game.fen)[row][file] !== '.';
}
function squareClick(square) {
  if (!canMove()) return;
  if (selected && legalFrom(selected).some(m => m.slice(2,4) === square)) { submitMove(selected, square); return; }
  const piece = pieceAt(square);
  if (piece !== '.' && pieceColor(piece) === game.turn) {
    selected = square; renderBoard(); return;
  }
  selected = null; renderBoard();
}
function pieceColor(piece) { return piece === piece.toUpperCase() ? 'w' : 'b'; }
function pieceAt(square) {
  if (!game) return '.';
  return parseBoard(game.fen)[8-Number(square[1])][square.charCodeAt(0)-97];
}
function squareName(row, col) { return String.fromCharCode(97+col) + (8-row); }
function renderBoard() {
  if (!game) return;
  const position = parseBoard(game.fen), last = game.moves.at(-1), targets = new Set(legalFrom(selected || '').map(m => m.slice(2,4)));
  boardEl.innerHTML = '';
  for (let dr=0; dr<8; dr++) for (let dc=0; dc<8; dc++) {
    const row = flipped ? 7-dr : dr, col = flipped ? 7-dc : dc, square = squareName(row,col), piece = position[row][col];
    const cell = document.createElement('div'); cell.className = `square ${(row+col)%2 ? 'dark' : 'light'}`; cell.dataset.square = square; cell.setAttribute('role','gridcell');
    if (last && (square === last.slice(0,2) || square === last.slice(2,4))) cell.classList.add('last-move');
    if (selected === square) cell.classList.add('selected');
    if (targets.has(square)) cell.classList.add(piece === '.' ? 'legal-empty' : 'legal-capture');
    if (piece !== '.') {
      const man = document.createElement('span'); man.className = `piece ${pieceColor(piece)==='w'?'white':'black'}`; man.textContent = glyphs[piece]; man.draggable = canMove() && pieceColor(piece) === game.turn; man.setAttribute('aria-label', `${pieceColor(piece)==='w'?'White':'Black'} ${pieceName(piece)}`);
      man.addEventListener('dragstart', ev => { if (!man.draggable) { ev.preventDefault(); return; } selected = square; ev.dataTransfer.setData('text/plain', square); ev.dataTransfer.effectAllowed = 'move'; setTimeout(renderBoard,0); });
      cell.append(man);
    }
    if ((!flipped && col===0) || (flipped && col===7)) { const rank=document.createElement('span'); rank.className='coord rank'; rank.textContent=String(8-row); cell.append(rank); }
    if ((!flipped && row===7) || (flipped && row===0)) { const file=document.createElement('span'); file.className='coord file'; file.textContent=String.fromCharCode(97+col); cell.append(file); }
    cell.addEventListener('click',()=>squareClick(square));
    cell.addEventListener('dragover',ev=>{if(selected){ev.preventDefault();ev.dataTransfer.dropEffect='move';}});
    cell.addEventListener('drop',ev=>{ev.preventDefault();const from=ev.dataTransfer.getData('text/plain')||selected;if(from)submitMove(from,square);});
    boardEl.append(cell);
  }
}
function pieceName(piece) { return ({p:'pawn',n:'knight',b:'bishop',r:'rook',q:'queen',k:'king'})[piece.toLowerCase()]; }
function renderHistory() {
  const list=document.querySelector('#move-list'); list.innerHTML='';
  if (!game.history.length) { list.innerHTML='<div class="empty-history"><span>♘</span><p>Your game will appear here.</p></div>'; }
  for (const row of game.history) {
    const el=document.createElement('div');el.className='move-row';
    const no=document.createElement('span');no.className='move-number';no.textContent=String(row.number).padStart(2,'0');
    const white=document.createElement('span');white.className='move-san';white.textContent=row.white;
    const black=document.createElement('span');black.className='move-san';black.textContent=row.black;
    el.append(no,white,black);list.append(el);
  }
  list.scrollTop=list.scrollHeight;
  document.querySelector('#move-count').textContent=`${game.moves.length} ${game.moves.length===1?'ply':'plies'}`;
}
function renderCaptured() {
  const white=game.captured.white, black=game.captured.black;
  document.querySelector('#white-captured').textContent=white.map(p=>glyphs[p]).join('');
  document.querySelector('#black-captured').textContent=black.map(p=>glyphs[p]).join('');
  const whiteScore=white.reduce((sum,p)=>sum+(values[p.toLowerCase()]||0),0), blackScore=black.reduce((sum,p)=>sum+(values[p.toLowerCase()]||0),0), diff=whiteScore-blackScore;
  document.querySelector('#material-score').textContent=diff===0?'Even material':`${diff>0?'White':'Black'} +${Math.abs(diff)}`;
}
function statusText() {
  const status=game.status, turn=game.turn==='w'?'White':'Black';
  const outcomes={checkmate:`${turn==='White'?'Black':'White'} wins by checkmate`,stalemate:'Draw by stalemate',fifty_move_draw:'Draw by the 50-move rule',insufficient_material_draw:'Draw · insufficient material',repetition_draw:'Draw by repetition',white_resigned:'Black wins · White resigned',black_resigned:'White wins · Black resigned'};
  if (outcomes[status]) return {title:outcomes[status],detail:'This game has ended',icon:status==='checkmate'?'♛':'½'};
  if (status==='check') return {title:`${turn} is in check`,detail:'Find a safe reply',icon:'!'};
  if (busy) return {title:'Engine is thinking',detail:'Searching for the next move',icon:'…'};
  if (game.mode==='computer' && game.turn!==game.playerColor) return {title:`${turn} to move`,detail:'PracticeBot is choosing a move',icon:'♟'};
  return {title:`${turn} to move`,detail:game.moves.length?'Your move':'Choose a piece to begin',icon:turn==='White'?'♙':'♟'};
}
function renderPlayers() {
  const bottomColor=flipped?'b':'w', topColor=bottomColor==='w'?'b':'w';
  const topName=game.mode==='local'?(topColor==='w'?'White':'Black'):(topColor===game.playerColor?'You':'PracticeBot');
  const bottomName=game.mode==='local'?(bottomColor==='w'?'White':'Black'):(bottomColor===game.playerColor?'You':'PracticeBot');
  document.querySelector('#opponent-name').textContent=topName;
  document.querySelector('#self-name').textContent=bottomName;
  document.querySelector('#opponent-caption').textContent=game.mode==='local'?'Playing locally':'Your opponent';
  document.querySelector('#self-caption').textContent=game.mode==='local'?`${bottomColor==='w'?'White':'Black'} · ${game.turn===bottomColor?'to move':'waiting'}`:`${bottomName} · ${bottomColor===game.playerColor?'Your color':'Engine'} · ${game.turn===bottomColor?'to move':'waiting'}`;
  document.querySelector('.avatar-dark').textContent=topColor==='w'?'♙':'♟';
  document.querySelector('.avatar-light').textContent=bottomColor==='w'?'♙':'♟';
  document.querySelector('#game-title').textContent=game.mode==='local'?'Local match':'vs PracticeBot';
  const active=game.turn;document.querySelector('#opponent-turn').classList.toggle('active',active===topColor&&!game.result);document.querySelector('#self-turn').classList.toggle('active',active===bottomColor&&!game.result);
}
function render() {
  if(!game)return;
  renderBoard();renderHistory();renderCaptured();renderPlayers();
  const status=statusText();document.querySelector('#status-title').textContent=status.title;document.querySelector('#status-detail').textContent=status.detail;document.querySelector('#status-icon').textContent=status.icon;
  const undoFloor=game.mode==='computer'&&game.playerColor==='b'?1:0;
  document.querySelector('#undo-button').disabled=game.moves.length<=undoFloor||busy;
  document.querySelector('#resign-button').disabled=!!game.result||busy;
  overlay.hidden=!busy;
}
function promotionChoice(from,to) {
  const choices=['q','r','b','n'];const options=document.querySelector('#promotion-options');options.innerHTML='';
  const color=pieceColor(pieceAt(from));
  return new Promise(resolve=>{
    promotionDialog.addEventListener('cancel',()=>resolve(null),{once:true});
    for(const choice of choices){const button=document.createElement('button');button.type='button';button.className='promotion-choice';button.textContent=glyphs[color==='w'?choice.toUpperCase():choice];button.title=pieceName(choice);button.addEventListener('click',()=>{promotionDialog.close();resolve(choice);},{once:true});options.append(button);}
    promotionDialog.showModal();
  });
}
async function submitMove(from,to) {
  if(!canMove() || !legalFrom(from).some(m=>m.slice(2,4)===to)) return;
  let move=from+to;
  const choices=legalFrom(from).filter(m=>m.slice(2,4)===to);
  if(choices.length>1) { const promotion=await promotionChoice(from,to); if(!promotion)return; move+=promotion; }
  selected=null;busy=true;render();
  try{game=await request('move',{move});}
  catch(error){showToast(error.message);}
  finally{busy=false;render();}
}
async function startNew(mode,color) {
  busy=true;render();
  try{game=await request('new',{mode,playerColor:color});flipped=mode==='computer'&&color==='b';selected=null;render();}
  catch(error){showToast(error.message);}
  finally{busy=false;render();}
}
document.querySelector('#flip-button').addEventListener('click',()=>{flipped=!flipped;selected=null;render();});
document.querySelector('#new-game-button').addEventListener('click',()=>dialog.showModal());
document.querySelector('#new-game-form').addEventListener('change',ev=>{if(ev.target.name==='mode'){document.querySelector('#color-picker').hidden=ev.target.value==='local';document.querySelector('#start-game-button').textContent=ev.target.value==='local'?'Start local game →':'Start game →';}});
document.querySelector('#new-game-form').addEventListener('submit',ev=>{
  if(ev.submitter?.value!=='start')return;
  ev.preventDefault();const mode=new FormData(ev.currentTarget).get('mode'),color=new FormData(ev.currentTarget).get('color');dialog.close();startNew(mode,color);
});
document.querySelector('#restart-button').addEventListener('click',()=>startNew(game.mode,game.playerColor));
document.querySelector('#undo-button').addEventListener('click',async()=>{busy=true;render();try{game=await request('undo');selected=null;}catch(e){showToast(e.message);}finally{busy=false;render();}});
document.querySelector('#resign-button').addEventListener('click',async()=>{if(!confirm('Resign this game?'))return;busy=true;render();try{game=await request('resign');}catch(e){showToast(e.message);}finally{busy=false;render();}});
document.querySelector('#new-game-form input[name="mode"][value="local"]').addEventListener('change',()=>document.querySelector('#color-picker').hidden=true);
document.querySelector('#new-game-form input[name="mode"][value="computer"]').addEventListener('change',()=>document.querySelector('#color-picker').hidden=false);
request('state').then(state=>{game=state;flipped=state.mode==='computer'&&state.playerColor==='b';render();}).catch(error=>showToast(error.message));
if('serviceWorker' in navigator) window.addEventListener('load',()=>navigator.serviceWorker.register('./service-worker.js').catch(error=>console.warn('Offline cache unavailable:',error)));
