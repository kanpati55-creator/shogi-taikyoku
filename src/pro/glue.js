// WebAssembly の「プロ」を engine.js の Shogi とつなぐ。Worker の中でも Node でも動く
function makePro(wasmBytes, netBytes, S) {
  let mod, x;
  const boot = () => {
    if (!mod) mod = new WebAssembly.Module(wasmBytes);
    const env = { __stack_pointer: new WebAssembly.Global({ value: 'i32', mutable: true }, 0x17fff0), __indirect_function_table: new WebAssembly.Table({ initial: 4, element: 'anyfunc' }), now: () => performance.now() };
    const mem = env.__linear_memory = new WebAssembly.Memory({ initial: 640 });
    x = new WebAssembly.Instance(mod, { env }).exports;
    if (x.memsize() > 640 * 65536) throw new Error('memory ' + x.memsize());
    new Uint8Array(mem.buffer).set(netBytes, x.netptr()); x.init(); return new Int32Array(mem.buffer, x.io(), 1024);
  };
  const io = boot();
  function load(sfen, moves) {
    const p = new S.Position(sfen); for (let i = 0; i < 81; i++) io[i] = p.board[i];
    for (let c = 0; c < 2; c++) for (let t = 0; t < 8; t++) io[81 + c * 8 + t] = p.hand[c][t]; io[97] = p.side; x.setup();
    for (const m of moves) { x.push(m); p.make(m); } return p;
  }
  function think(sfen, moves, opt) {
    const p = load(sfen, moves), all = p.legalMoves(); if (!all.length) return { move: 0, score: -S.MATE, depth: 0, nodes: 0, ms: 0 };
    // 歩・角・飛の「成らない」手と、反則負けになる千日手は候補から外す
    let root = all.filter(m => { const f = m >> 7 & 127; if (f > 80 || m >> 14) return true; const q = Math.abs(p.board[f]); return !((q === S.FU || q === S.KA || q === S.HI) && all.includes(m | 1 << 14)); });
    const safe = root.filter(m => S.repetition(sfen, moves.concat(m)) !== p.side); if (safe.length) root = safe;
    io[128] = root.length; root.forEach((m, i) => io[129 + i] = m);
    const t0 = performance.now(), move = x.go(opt.time || 1000, opt.depth || 60);
    return { move, score: io[2], depth: io[1], nodes: io[3], ms: performance.now() - t0 };
  }
  return { think, load, x, io };
}
