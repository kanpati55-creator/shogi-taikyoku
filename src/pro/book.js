// book.txt を、局面ごとの候補手の表に直す。  node src/pro/book.js 重み で点検もできる
const fs = require('fs'), path = require('path'), r = f => fs.readFileSync(path.join(__dirname, f), 'utf8');
const Z = '１２３４５６７８９', K = '一二三四五六七八九';
// 定跡の名前から、ヒントの「作戦」のどれにあたるか（振り飛車は、振る側の手だけ）
function plansOf(name, side) {
  const w = ['四間飛車', '三間飛車', '中飛車', '矢倉', '棒銀'].find(w => name.includes(w)); if (!w) return [];
  return /飛車$/.test(w) && side !== (/^先手/.test(name) ? 0 : 1) ? [] : [w];
}
function build(S, each) {
  const H = S.STARTS.hirate.sfen, book = {};
  for (const line of r('book.txt').split('\n')) {
    if (!line.trim() || line[0] === '#') continue; const [name, rest] = line.split(': '), p = new S.Position(H), ms = [];
    for (const w of rest.trim().split(' ')) {
      const q = w.match(/^(\d)(\d)(\D+?)(?:\((\d\d)\))?$/), c = p.legalMoves().filter(m => { const t = S.moveText(p, m, -1), a = t.replace(/\(.*|打$/, ''); return a === Z[q[1] - 1] + K[q[2] - 1] + q[3] && (!q[4] || t.includes(`(${q[4]})`)); });
      if (c.length !== 1) throw new Error(`${name} の ${w}: 候補 ${c.length}（${ms.length + 1}手目）`);
      const k = p.key(); (book[k] = book[k] || []); if (!book[k].includes(c[0])) book[k].push(c[0]); for (const w of plansOf(name, p.side)) { const q = book[k + '|' + w + p.side] = book[k + '|' + w + p.side] || []; if (!q.includes(c[0])) q.push(c[0]); } p.make(c[0]); ms.push(c[0]); if (each) each(name, w, ms, H);
    }
  }
  return book;
}
module.exports = { build };
if (require.main === module) {
  const S = new Function(r('../engine.js') + ';return Shogi;')(), makePro = new Function(r('glue.js') + ';return makePro;')();
  const P = makePro(require('./build.js').wasm(), fs.readFileSync(process.argv[2]), S), seen = {}, rows = {}; let prev = 0, pn = '';
  const b = build(S, (name, w, ms, H) => { const k = ms.join(); if (!(k in seen)) { const x = P.think(H, ms, { time: 120 }); seen[k] = ms.length % 2 ? -x.score : x.score; } if (name !== pn) prev = 40, pn = name; const v = seen[k], lost = ms.length % 2 ? prev - v : v - prev; (rows[name] = rows[name] || []).push(lost > 90 ? `【${ms.length}手目 ${w} ${prev}→${v}】` : ''); prev = v; rows[name].end = v; });
  for (const n in rows) console.log(n, '最後の点数(先手から)', rows[n].end, rows[n].filter(Boolean).join(' '));
  console.log('局面の数', Object.keys(b).length);
}
