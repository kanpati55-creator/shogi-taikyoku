// 強さ比べ。 node src/pro/match.js 秒 A B  … A,B は {"pro":"重み","time":ms} か {"time":ms}（JS版。本気は {"time":3000}）
const fs = require('fs'), path = require('path'), r = f => fs.readFileSync(path.join(__dirname, f), 'utf8');
const S = new Function(r('../engine.js') + ';return Shogi;')(), makePro = new Function(r('glue.js') + ';return makePro;')();
const sec = +process.argv[2], [A, B] = [3, 4].map(i => JSON.parse(process.argv[i])), seed = +(process.env.SEED || 0), H = S.STARTS.hirate.sfen;
const { wasm } = require('./build.js'); for (const o of [A, B]) if (o.pro) o.e = makePro(o.wasm ? fs.readFileSync(o.wasm) : wasm(), fs.readFileSync(o.pro), S);
const T0 = Date.now(), w = { W: 0, L: 0, D: 0 }; let dA = 0, dB = 0, nA = 0, nB = 0, len = 0, games = 0, opening = [];
for (let g = 0; Date.now() - T0 < sec * 1000; g++) {
  const me = g % 2, ms = [], p = new S.Position(H); let res = 'D', run = 0;
  if (me === 0 || !opening.length) { // 出だし6手をばらつかせ、先後を入れ替えて2局ずつ
    do { opening = []; const q = new S.Position(H); for (let i = 0; i < 6; i++) { const m = S.think(H, opening, { depth: 2, noise: 30, time: 1000 }).move; q.make(m); opening.push(m); } } while (0);
  }
  for (const m of opening) { p.make(m); ms.push(m); }
  for (let i = 0; i < 320; i++) {
    const legal = p.legalMoves(); if (!legal.length) { res = p.side === me ? 'L' : 'W'; break; }
    const o = p.side === me ? A : B, x = o.e ? o.e.think(H, ms, o) : S.think(H, ms, o);
    if (!legal.includes(x.move)) throw new Error('反則の手 ' + x.move + ' ' + ms.join(','));
    if (p.side === me) dA += x.depth, nA++; else dB += x.depth, nB++;
    const sc = p.side === me ? x.score : -x.score; run = Math.abs(sc) > 3000 ? (Math.sign(run) === Math.sign(sc) ? run + Math.sign(sc) : Math.sign(sc)) : 0;
    if (Math.abs(run) >= 6) { res = run > 0 ? 'W' : 'L'; break; }
    p.make(x.move); ms.push(x.move); const rep = S.repetition(H, ms); if (rep !== null) { res = rep === 'draw' ? 'D' : rep === me ? 'L' : 'W'; break; }
  }
  w[res]++; games++; len += ms.length;
}
console.log(w.W, w.L, w.D, Math.round(len / games), (dA / nA).toFixed(1), (dB / nB).toFixed(1));
