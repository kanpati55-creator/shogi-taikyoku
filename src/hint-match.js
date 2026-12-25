// 「ヒントどおりに指したら勝てるか」を、アプリと同じ設定の対局で確かめる。
// node src/hint-match.js 強さ(1〜6) 局数   環境変数 SCALE=0.1 で両者の時間を1/10に、START=roku などで駒落ち   PLAN=四間飛車 で作戦を固定（PLAN= で作戦なし）
const fs = require('fs'), path = require('path'), r = f => fs.readFileSync(path.join(__dirname, f), 'utf8');
const S = new Function(r('engine.js') + ';return Shogi;')(), makePro = new Function(r('pro/glue.js') + ';return makePro;')();
const LEVELS = new Function(r('page.html').match(/const LEVELS = \[[\s\S]*?\}\];/)[0] + ';return LEVELS;')();
const L = LEVELS[process.argv[2] - 1], n = +process.argv[3], SC = +(process.env.SCALE || 1), start = S.STARTS[process.env.START || 'hirate'].sfen;
const wasm = require('./pro/build.js').wasm(), net = fs.readFileSync(path.join(__dirname, 'pro/net.bin')), book = require('./pro/book.js').build(S), mk = () => makePro(wasm, net, S);
const H = mk(), C = L.opt.pro && mk(), ht = (L.hint || 1500) * SC, opt = { ...L.opt, time: L.opt.time * SC };
for (let g = 0; g < n; g++) {
  const show = [], seen = {}, me = (g + +(process.env.FIRST || 0)) % 2, ms = [], p = new S.Position(start); let res = '引分';
  const all = Object.keys(makePro.PLANS), plan = process.env.PLAN === undefined ? all[(g + +(process.env.FIRST || 0)) % all.length] : process.env.PLAN; for (let i = 0; i < 400; i++) {
    const bk = p.board.join(); seen[bk] = (seen[bk] || 0) + 1; const legal = p.legalMoves(); if (!legal.length) { res = p.side === me ? '負け' : '勝ち'; break; }
    const b = opt.book && book[p.key()], m = p.side === me ? H.think(start, ms, { time: ht, mate: 12, plan, book }).move : b ? b[Math.random() * b.length | 0] : C ? C.think(start, ms, opt).move
      : S.think(start, ms, ms.length < 4 && !opt.noise ? { depth: 2, noise: 15, time: 2000 } : opt).move;
    if (!legal.includes(m)) throw new Error('反則の手: ' + m);
    if (process.env.SHOW && i < 50) show.push((p.side === me ? '*' : '') + S.moveText(p, m, -1).replace(/\(.*/, '')); p.make(m); ms.push(m); const rep = S.repetition(start, ms); if (rep !== null) { res = rep === 'draw' ? '引分' : rep === me ? '負け' : '勝ち'; break; }
  }
  console.log(`相手=${L.name} ${res} ヒント=${me ? '後手' : '先手'} 作戦=${plan || 'なし'} ${ms.length}手 同じ盤面は最多${Math.max(...Object.values(seen))}回${show.length ? '\n   ' + show.join(' ') : ''}`);
}
