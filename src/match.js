// 強さの段階がきちんと並んでいるかを、コンピューター同士の対局で確かめる。 node src/match.js 弱い方 強い方 局数
const fs = require('fs'), path = require('path');
const S = new Function(fs.readFileSync(path.join(__dirname, 'engine.js'), 'utf8') + ';return Shogi;')();
const LV = { 1: { depth: 1, noise: 400, time: 3000 }, 2: { depth: 2, noise: 90, time: 3000 }, 3: { depth: 3, noise: 35, time: 3000 }, 4: { depth: 4, time: 1000 }, 5: { time: 700 } };
const [a, b, n] = process.argv.slice(2).map(Number), start = S.STARTS.hirate.sfen;
const win = { [a]: 0, [b]: 0, draw: 0 }; let len = 0, maxMs = 0;
for (let g = 0; g < n; g++) {
  const who = g % 2 ? [a, b] : [b, a], ms = [], p = new S.Position(start); let res = 'draw';
  for (let i = 0; i < 300; i++) {
    const legal = p.legalMoves(); if (!legal.length) { res = who[p.side ^ 1]; break; }
    const r = i < 4 ? { move: S.think(start, ms, { depth: 2, noise: 15, time: 2000 }).move } : S.think(start, ms, LV[who[p.side]]);
    if (!legal.includes(r.move)) throw new Error('反則の手: ' + r.move);
    maxMs = Math.max(maxMs, r.ms || 0); p.make(r.move); ms.push(r.move);
    const rep = S.repetition(start, ms); if (rep !== null) { res = rep === 'draw' ? 'draw' : who[rep ^ 1]; break; }
  }
  win[res]++; len += p.undoStack.length;
}
console.log(`段階${a} 対 段階${b}: ${win[a]}勝 - ${win[b]}勝 引分${win.draw} / 平均${Math.round(len / n)}手 / 最長思考${Math.round(maxMs)}ms`);
