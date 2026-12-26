// index.html と pro.js を作る。 node src/build.js で実行（プロの頭脳を作り直すには Mac標準の clang が必要）
const fs = require('fs'), path = require('path'), crypto = require('crypto'), r = f => fs.readFileSync(path.join(__dirname, f), 'utf8'), out = f => path.join(__dirname, '..', f);
const engine = r('engine.js'), S = new Function(engine + ';return Shogi;')();
const wasm = require('./pro/build.js').wasm(), net = fs.readFileSync(path.join(__dirname, 'pro/net.bin')), book = require('./pro/book.js').build(S);
const pro = `// 「プロ」の頭脳（読みのプログラム・学んだ重み・定跡）。src/pro/ から自動で作ったもの。直接編集しない
// 学習データ: https://huggingface.co/datasets/nodchip/shogi_hao_depth9 (MIT License)
var SHOGI_PRO={wasm:"${wasm.toString('base64')}",net:"${net.toString('base64')}",book:${JSON.stringify(book)}};\n`;
fs.writeFileSync(out('pro.js'), pro);
const ver = crypto.createHash('sha1').update(pro).digest('hex').slice(0, 8);
// 画面の左上に出す版の日付（作った日時）。開きっぱなしの古い画面を見分けるため
const built = new Date().toLocaleString('ja-JP', { timeZone: 'Asia/Tokyo', month: 'numeric', day: 'numeric', hour: 'numeric', minute: '2-digit' });
fs.writeFileSync(out('index.html'), r('page.html').replace('/*ENGINE*/', () => '\n' + engine + '\n' + r('pro/glue.js')).replace('/*PROVER*/', ver).replace('/*BUILT*/', built));
console.log(`index.html と pro.js（${(pro.length / 1e6).toFixed(1)}MB）を作りました`);
