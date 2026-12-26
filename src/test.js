// ルールの自動テスト。 node src/test.js で実行
const fs = require('fs'), path = require('path');
const Shogi = new Function(fs.readFileSync(path.join(__dirname, 'engine.js'), 'utf8') + ';return Shogi;')();
const { Position, STARTS, FU } = Shogi;
let bad = 0;
const eq = (name, got, want) => { const ok = got === want; if (!ok) bad++; console.log((ok ? 'OK ' : 'NG ') + name + ' : ' + got + (ok ? '' : ' (正解 ' + want + ')')); };
const perft = (p, d) => { const l = p.legalMoves(); if (d === 1) return l.length; let n = 0; for (const m of l) { p.make(m); n += perft(p, d - 1); p.undo(); } return n; };
const sq = (f, r) => (r - 1) * 9 + 9 - f;
const mv = (a, b, c, d, pr) => sq(c, d) | sq(a, b) << 7 | (pr ? 1 << 14 : 0), drop = (t, c, d) => sq(c, d) | (81 + t) << 7;

const p = new Position(STARTS.hirate.sfen);
[30, 900, 25470, 719731].forEach((w, i) => eq('初期局面 ' + (i + 1) + '手先の局面数', perft(p, i + 1), w));
const mt = new Position('l6nl/5+P1gk/2np1S3/p1p4Pp/3P2Sp1/1PPb2P1P/P5GS1/R8/LN4bKL w GR5pnsg 1');
[207, 28684].forEach((w, i) => eq('中盤の複雑な局面 ' + (i + 1) + '手先', perft(mt, i + 1), w));
eq('合法手が最多の局面', new Position('R8/2K1S1SSk/4B4/9/9/9/9/9/1L1L1L3 b RBGSNLP3g3n17p 1').legalMoves().length, 593);

// 打ち歩詰め: 1一玉の頭に歩を打つと詰む形は反則、逃げ道があれば打てる
const uf = new Position('6snk/9/7G1/9/9/9/9/9/4K4 b P 1');
eq('打ち歩詰めは打てない', uf.legalMoves().includes(drop(FU, 1, 2)), false);
eq('逃げ道があれば打てる', new Position('7nk/9/9/9/9/9/9/9/4K4 b P 1').legalMoves().includes(drop(FU, 1, 2)), true);
eq('二歩は打てない', new Position('4k4/9/9/9/9/9/4P4/9/4K4 b P 1').legalMoves().some(m => (m >> 7 & 127) === 82 && (m & 127) % 9 === 4), false);

// 指して戻すと元どおり・指紋と点数の差分計算が正しいか（でたらめ対局）
let okUndo = true, okInc = true, plies = 0;
for (let g = 0; g < 60; g++) {
  const q = new Position(STARTS.hirate.sfen);
  for (let i = 0; i < 150; i++) {
    const l = q.legalMoves(); if (!l.length) break;
    const before = [...q.board, ...q.hand[0], ...q.hand[1], q.key(), q.score, q.king.join()].join();
    const m = l[Math.random() * l.length | 0];
    q.make(m); q.undo();
    if ([...q.board, ...q.hand[0], ...q.hand[1], q.key(), q.score, q.king.join()].join() !== before) okUndo = false;
    q.make(m); plies++;
    const k = q.key(), s = q.score; q.refresh(); if (q.key() !== k || q.score !== s) okInc = false;
  }
}
eq('指して戻すと元どおり (' + plies + '手)', okUndo, true); eq('差分計算', okInc, true);

// 千日手
const loop = [mv(2, 8, 3, 8), mv(8, 2, 7, 2), mv(3, 8, 2, 8), mv(7, 2, 8, 2)];
eq('同じ局面3回では続行', Shogi.repetition(STARTS.hirate.sfen, [...loop, ...loop]), null);
eq('同じ局面4回で千日手', Shogi.repetition(STARTS.hirate.sfen, [...loop, ...loop, ...loop]), 'draw');
const ps = '4k4/9/9/9/9/9/9/9/R3K4 b - 1'; // 飛車で王手をかけ続ける
const pl = [mv(9, 9, 9, 1), mv(5, 1, 5, 2), mv(9, 1, 9, 2), mv(5, 2, 5, 1)], pl2 = [mv(9, 2, 9, 1), mv(5, 1, 5, 2), mv(9, 1, 9, 2), mv(5, 2, 5, 1)];
eq('連続王手の千日手は王手した側の負け', Shogi.repetition(ps, [...pl, ...pl2, ...pl2, ...pl2]), 0);

// 思考: 詰みを見つける・ただの駒を取る
const t1 = Shogi.think('4k4/9/4P4/9/9/9/9/9/4K4 b G 1', [], { time: 1000 });
eq('1手詰め（頭金）', t1.move, drop(5, 5, 2));
const r = Shogi.think(STARTS.hirate.sfen, [], { time: 2000 });
console.log('初手の読み: 深さ' + r.depth + ' / ' + Math.round(r.nodes / r.ms) + '千局面/秒 / ' + Shogi.moveText(p, r.move));
// 相手とヒントが別々の頭脳で考えるか（同じだと、ヒントが読んだ記憶を相手が使えてしまう）
{
  const src = new Function(fs.readFileSync(path.join(__dirname, 'page.html'), 'utf8').match(/const WORKER = `[\s\S]*?`;/)[0] + ';return WORKER;')();
  const run = fail => { const out = []; let made = 0; const mk = () => { if (++made > fail) throw new Error('memory'); const id = made; return { x: { clear() { out.push('clear' + id); } }, think: () => ({ move: id }) }; };
    const f = new Function('Shogi', 'makePro', 'postMessage', 'let onmessage' + src + ';return onmessage;')({ think: () => ({ move: 0 }) }, mk, m => out.push(m.bad ? 'bad' : m.r.move));
    f({ data: { pro: {} } }); for (const opt of [{ pro: 1 }, { pro: 1, mate: 12 }, { pro: 1 }, { pro: 1, mate: 12 }, {}]) f({ data: { id: 1, opt } }); return out.join(); };
  eq('相手とヒントの頭脳は別', run(9), '1,2,1,2,0');
  eq('頭脳を1つしか作れないときは、毎回記憶を消して使う', run(1), '1,clear1,1,clear1,1,clear1,1,0');
  eq('頭脳を作れないときは代役', run(0), 'bad,0,0,0,0,0');
}
console.log(bad ? '\n失敗 ' + bad + ' 件' : '\nすべて合格'); process.exit(bad ? 1 : 0);
