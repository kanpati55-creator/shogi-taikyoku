// 「ヒントどおりに指したら勝てるか」を、アプリと同じ設定の対局で確かめる。
// node src/hint-match.js 強さ(1〜5) 局数 [ヒントの設定JSON]
const fs = require('fs'), path = require('path');
const S = new Function(fs.readFileSync(path.join(__dirname, 'engine.js'), 'utf8') + ';return Shogi;')();
const page = fs.readFileSync(path.join(__dirname, 'page.html'), 'utf8');
const LEVELS = new Function(page.match(/const LEVELS = \[[\s\S]*?\}\];/)[0] + ';return LEVELS;')();
const lv = +process.argv[2] - 1, n = +process.argv[3], first = +(process.env.FIRST || 0);
const HINT = process.argv[4] ? JSON.parse(process.argv[4]) : { time: LEVELS[lv].hint || 1500, careful: true };
const SC = +(process.env.SCALE || 1); // 両者の持ち時間を同じ割合で縮めて、早く終わらせる
for (const o of [HINT, LEVELS[lv].opt]) o.time *= SC;
const start = S.STARTS.hirate.sfen;
for (let g = 0; g < n; g++) {
  const me = (g + first) % 2, ms = [], p = new S.Position(start), dep = [[], []], sc = []; let res = '引分';
  for (let i = 0; i < 400; i++) {
    const legal = p.legalMoves(); if (!legal.length) { res = p.side === me ? '負け' : '勝ち'; break; }
    const hint = p.side === me;
    const opt = hint ? HINT : ms.length < 4 && !LEVELS[lv].opt.noise ? { depth: 2, noise: 15, time: 2000 } : LEVELS[lv].opt;
    const r = S.think(start, ms, opt);
    if (!legal.includes(r.move)) throw new Error('反則の手: ' + r.move);
    if (r.depth) dep[hint ? 0 : 1].push(r.depth);
    if (hint) sc.push(r.score);
    p.make(r.move); ms.push(r.move);
    const rep = S.repetition(start, ms); if (rep !== null) { res = rep === 'draw' ? '引分' : rep === me ? '負け' : '勝ち'; break; }
  }
  const av = a => (a.reduce((x, y) => x + y, 0) / a.length).toFixed(1);
  console.log(`${res} 相手=${LEVELS[lv].name} ヒント=${me ? '後手' : '先手'} ${ms.length}手 平均の読み ヒント${av(dep[0])}/相手${av(dep[1])}`);
}
