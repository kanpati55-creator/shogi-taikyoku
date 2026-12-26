// プロの思考の検査。 node src/pro/test.js 重みファイル
const fs = require('fs'), path = require('path'), r = f => fs.readFileSync(path.join(__dirname, f), 'utf8');
const S = new Function(r('../engine.js') + ';return Shogi;')(), makePro = new Function(r('glue.js') + ';return makePro;')();
const P = makePro(require('./build.js').wasm(), fs.readFileSync(process.argv[2]), S); let bad = 0;
const ck = (n, a, b) => { const ok = a === b; if (!ok) bad++; console.log(ok ? 'OK' : '不合格', n, a, ok ? '' : '正解 ' + b); };
const H = S.STARTS.hirate.sfen;
// 「成らない手を作らない」ので、JS側も同じ手だけを数えて比べる
const fperft = (p, d) => { let t = 0; const l = p.legalMoves(); for (const m of l) { const f = m >> 7 & 127, q = f < 81 ? Math.abs(p.board[f]) : 0, z = (p.side ? 80 - (m & 127) : m & 127) / 9 | 0; if (f < 81 && !(m >> 14) && l.includes(m | 1 << 14) && (q === S.FU || q === S.KA || q === S.HI || (q === S.KY && z < 2))) continue; if (d === 1) { t++; continue; } p.make(m); t += fperft(p, d - 1); p.undo(); } return t; };
P.load(H, []); for (const d of [1, 2, 3, 4]) ck('手の数 初形 ' + d + '手', P.x.perft(d), fperft(new S.Position(H), d));
for (const s of ['l6nl/5+P1gk/2np1S3/p1p4Pp/3P2Sp1/1PPb2P1P/P5GS1/R8/LN4bKL w RGgsn5p 1', '8l/1l+R2P3/p2pBG1pp/kps1p4/Nn1P2G2/P1P1P2PP/1PS6/1KSG3+r1/LN2+p3L w Sbgn3p 1', 'l4S2l/4g1gs1/5p1p1/pr2N1pkp/4Gn3/PP3PPPP/2GPP4/1K7/L3r+s2L w BS2N5Pb 1', '4k4/9/9/9/9/9/9/9/4K4 b RBGSNLPrbgsnlp 1']) { const p = P.load(s, []); ck('手の数 ' + s.slice(0, 18), P.x.perft(2), fperft(p, 2)); }
P.load(H, []); ck('点数の差分計算のずれ', P.x.selfcheck(300), 0);
P.load('l6nl/5+P1gk/2np1S3/p1p4Pp/3P2Sp1/1PPb2P1P/P5GS1/R8/LN4bKL w RGgsn5p 1', []); ck('点数の差分計算のずれ（終盤）', P.x.selfcheck(300), 0);
const c = P.think(H, [], { time: 1000 }); console.log('初手', S.moveText(new S.Position(H), c.move, -1), '点数', c.score, '深さ', c.depth, Math.round(c.nodes / c.ms), '千局面/秒');
const e = s => { P.load(s, []); return P.x.evalnow(); };
console.log('点数の例: 初形', e(H), ' 飛車落ちの下手', e('lnsgkgsnl/7b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1'), ' 二枚落ちの下手', e('lnsgkgsnl/9/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1'), ' 歩1枚多い', e('lnsgkgsnl/1r5b1/pppp1pppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b P 1'));
// 詰み探し: 手数。0は詰みなし（歩を打って詰ますのは反則）
const mt = s => { P.load(s, []); return P.x.mate(500) ? P.io[4] : 0; };
ck('詰み 頭金', mt('4k4/9/4P4/9/9/9/9/9/4K4 b G 1'), 1); ck('詰み 香を打つ', mt('7nk/9/7+P1/9/9/9/9/9/4K4 b L 1'), 1); ck('打ち歩詰めは不可', mt('7nk/9/7+P1/9/9/9/9/9/4K4 b P 1'), 0); ck('詰みなし', mt('4k4/9/9/9/9/9/9/9/4K4 b G 1'), 0);
{ // 実際の対局（ふつうの読みが見落とした詰み）を最後まで指し、相手がどう受けても詰むか
  const g = [7860,2460,6699,3621,7215,655,8248,3105,9536,18488,8248,784,10053,2072,7602,2589,7989,267,6828,148,7344,2718,8891,526,7601,4266,9665,2331,6957,1429,6441,1281,9794,396,9923,3105,5538,3234,8994,1945,4422,10539,8522,920,9536,3113,8635,4782,7214,11160,8376,3750,10528,3104,5926,2597,7225,3492,10546,4653,10559,3879,6311,22198,8118,10559,9279,10541,6957,10550,8118,21174,8246,45,6957,21692,7612,10651,10532,3492,5796,16567,10530,3234,10654,2718,5022,7097,4635,7351,10789,7113,10515,9416,10687,10626,10781,285,4893,4144,11154,22584,18826,10803,9031,7214,10663,5935,18716,10499,3474,10763,1291,1547,2313,6079,1170,8103,10815,5022,10884,1798,21140];
  P.load(H, g); ck('詰み 実戦の9手詰', P.x.mate(500) > 0 && P.io[4] === 9, true);
  for (let q = 0; q < 20; q++) { const l = g.slice(), p = new S.Position(H); l.forEach(m => p.make(m)); let i = 0; for (; i < 60; i++) { const L = p.legalMoves(); if (!L.length) break; let m; if (i % 2) m = L[Math.random() * L.length | 0]; else { P.load(H, l); m = P.x.mate(500); if (!L.includes(m)) { i = 99; break; } } p.make(m); l.push(m); } if (i > 59 || p.side === (g.length & 1)) { ck('詰みの手順', i, '詰み'); break; } }
}
// 点検: 指すと詰まされる手を選ばない（2026-12-25 に実際に見落としていた局面から）
{ let bad2 = 0; const L = JSON.parse(r('test-mated.json')); for (const h of L) { P.x.clear(); const m = P.think(H, h, { time: 1000, mate: 12 }).move; P.load(H, h.concat(m)); if (P.x.mate(500)) bad2++; } ck('指すと詰まされる手（' + L.length + '問中2問まで）', bad2 <= 2, true); }
{ // 勝勢なのに「１四歩打・１三歩成」をくり返して歩を捨てていた局面（2026-12-25）。くり返しの手を選ばない
  const h = JSON.parse(r('test-loop.json')), p = P.load(H, h); for (const t of [500, 1500]) { P.x.clear(); const m = P.think(H, h, { time: t, mate: 12 }).move; ck('歩を捨てるくり返しをしない ' + S.moveText(p, m, -1), S.moveText(p, m, -1).startsWith('１四歩'), false); }
}
{ // 寄せ（2026-12-26 の実戦から）: 王手をかけない決め手「３五銀打」を見つける／29手かかっていた詰みを、もっと短く詰ます
  const T = JSON.parse(r('test-finish.json')); P.x.clear(); const m = P.think(H, T.quiet, { time: 10000, mate: 12 }); ck('静かな決め手 ' + S.moveText(P.load(H, T.quiet), m.move, -1), m.score > 29000, true);
  P.x.clear(); const a = P.think(H, T.long, { time: 5000, mate: 12 }); ck('短い詰み（' + (30000 - a.score) + '手）', 30000 - a.score <= 23, true);
  const p = new S.Position(H), h = T.long.slice(); h.forEach(m => p.make(m)); let i = 0; for (; i < 40; i++) { const L = p.legalMoves(); if (!L.length) break; const m = i % 2 ? L[Math.random() * L.length | 0] : P.think(H, h, { time: 2000, mate: 12 }).move; p.make(m); h.push(m); } ck('見つけた詰みを最後まで（' + i + '手）', !p.legalMoves().length && i % 2 === 1, true);
}
// 作戦: アプリと同じく定跡つきで30手まで指す。振り飛車なら飛車を必ず振り、ほかは作戦の手が4回以上入るか（後手の矢倉は、相手の角交換などで組めないことがあるので1回以上）
const book = require('./book.js').build(S);
for (const n in makePro.PLANS) for (const me of [0, 1]) {
  const h = [], p = new S.Position(H); let c = 0, swung = !/飛車/.test(n);
  for (let i = 0; i < 30; i++) { const x = P.think(H, h, p.side === me ? { time: 400, mate: 12, plan: n, book } : { time: 80 }); if (!p.legalMoves().includes(x.move)) throw new Error('反則の手'); if (p.side === me) { if (x.plan) c++; const a = x.move >> 7 & 127, b = x.move & 127; if (a < 81 && Math.abs(p.board[a]) === S.HI && (me ? 8 - b % 9 : b % 9) < 6) swung = true; } p.make(x.move); h.push(x.move); }
  ck(`作戦 ${n} ${me ? '後手' : '先手'}（作戦の手 ${c}回）`, /飛車/.test(n) ? swung : c > (n === '矢倉' && me ? 0 : 3), true);
}
console.log(bad ? bad + '件 不合格' : 'すべて合格'); process.exit(bad ? 1 : 0);
