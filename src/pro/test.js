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
console.log(bad ? bad + '件 不合格' : 'すべて合格'); process.exit(bad ? 1 : 0);
