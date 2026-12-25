// engine.c を WebAssembly に変換する（Mac標準の clang だけを使う）
const fs = require('fs'), path = require('path'), { execFileSync } = require('child_process');
function wasm(extra = [], src = path.join(__dirname, 'engine.c')) {
  const tmp = path.join(require('os').tmpdir(), `pro-${process.pid}.o`);
  execFileSync('clang', ['--target=wasm32', '-O3', '-ffast-math', '-msimd128', '-mbulk-memory', '-nostdlib', '-w', '-I' + __dirname, ...extra, '-c', src, '-o', tmp]);
  const b = fs.readFileSync(tmp); fs.unlinkSync(tmp);
  // 出力口（export）はすでに入っているので、リンク用の付録（id 0）を外すだけでそのまま動く
  const out = [b.subarray(0, 8)];
  for (let p = 8; p < b.length;) { const at = p, id = b[p++]; let r = 0, s = 0, x; do { x = b[p++]; r += (x & 127) * 2 ** s; s += 7; } while (x & 128); p += r; if (id) out.push(b.subarray(at, p)); }
  return Buffer.concat(out);
}
module.exports = { wasm };
