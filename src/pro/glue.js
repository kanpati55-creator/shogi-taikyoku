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
  // 作戦: いまの局面で指せる組み立ての手（まだ終わっていない早い段から2つぶん）
  function planMoves(p, legal, name) {
    const g = p.side, sq = n => { const s = (n % 10 - 1) * 9 + 9 - (n / 10 | 0); return g ? 80 - s : s; }, out = []; let rows = 0;
    for (const row of makePro.PLANS[name]) {
      const c = row.split(' ').map(w => { const [, a, k, b] = w.match(/(\d+)(.)(\d+)/), m = sq(+b) | sq(+a) << 7; return Math.abs(p.board[m >> 7]) === '歩香桂銀金角飛玉'.indexOf(k) + 1 && legal.includes(m) ? m : 0; }).filter(Boolean);
      if (c.length) { out.push(...c); if (++rows === makePro.T.rows) break; }
    }
    return out;
  }
  function offPlan(p, m, name) {
    if (!/飛車/.test(name) || (m >> 7 & 127) > 80) return false;
    const n = s => { if (p.side) s = 80 - s; return (9 - s % 9) * 10 + (s / 9 | 0) + 1; }, a = n(m >> 7 & 127), b = n(m & 127), k = Math.abs(p.board[m >> 7 & 127]); if (p.board[m & 127]) return false; // 駒を取る手は止めない
    return k === S.HI ? b < 50 && b % 10 > 6 : k === 8 ? a < 50 && b > a && b > 39 : k === 4 ? a === 38 : k === 1 && a === 27;
  }
  function think(sfen, moves, opt) {
    if (opt.plan && moves.length < 60) { // 作戦の手に小さなおまけの点を付けて読む。少しずつの損が積み重ならないよう、形勢が下がるほどおまけを減らす
      const T = makePro.T, p = load(sfen, moves), all = p.legalMoves(), o = { ...opt, plan: null }, bk = opt.book && opt.book[p.key() + '|' + opt.plan + p.side];
      if (bk) return { move: bk[Math.random() * bk.length | 0], score: 0, depth: 0, nodes: 0, ms: 0, plan: true }; // 定跡どおりの局面
      const c = p.inCheck() || moves.length > 49 ? [] : planMoves(p, all, opt.plan), off = p.inCheck() ? [] : all.filter(m => offPlan(p, m, opt.plan)); if (!c.length && !off.length) return think(sfen, moves, o);
      const s = think(sfen, moves, { ...o, time: opt.time * .1, mate: 0 }).score, room = s + (/飛車/.test(opt.plan) ? T.furi : T.i), v = Math.max(T.min, Math.min(T.tol, room));
      for (const m of c) x.bonus(m, Math.abs(p.board[m >> 7 & 127]) === S.HI ? T.rook : v); // 飛車を振る手は作戦の要なので、大きな損でなければ指す
      for (const m of off) x.bonus(m, -v); // 振り飛車で、飛車を元の側へ戻す・囲いをくずす手は減点
      const r = think(sfen, moves, { ...o, time: opt.time * .9 }); x.bonus(0, 0); return c.includes(r.move) ? { ...r, plan: true } : r;
    }
    const p = load(sfen, moves), all = p.legalMoves(); if (!all.length) return { move: 0, score: -S.MATE, depth: 0, nodes: 0, ms: 0 };
    // 歩・角・飛の「成らない」手と、反則負けになる千日手は候補から外す
    let root = all.filter(m => { const f = m >> 7 & 127; if (f > 80 || m >> 14) return true; const q = Math.abs(p.board[f]); return !((q === S.FU || q === S.KA || q === S.HI) && all.includes(m | 1 << 14)); });
    if (opt.mate && root.length > 1) { // 前と同じ盤面に、持ち駒だけ損して戻ってきたら、前に指した手はもう選ばない
      const q = new S.Position(sfen), me = p.side, b = p.board.join(), used = []; for (const m of moves) { if (q.side === me && q.board.join() === b && q.hand[me].some((n, t) => n > p.hand[me][t]) && q.hand[me].every((n, t) => n >= p.hand[me][t])) used.push(m); q.make(m); }
      const rest = root.filter(m => !used.includes(m)); if (rest.length) root = rest;
    }
    const safe = root.filter(m => S.repetition(sfen, moves.concat(m)) !== p.side); if (safe.length) root = safe;
    io[128] = root.length; root.forEach((m, i) => io[129 + i] = m);
    io[121] = opt.mate || 0; const t0 = performance.now(), move = x.go(opt.time || 1000, opt.depth || 60);
    return { move, score: io[2], depth: io[1], nodes: io[3], ms: performance.now() - t0 };
  }
  return { think, load, x, io };
}
// 作戦の組み立て（先手から見た「元の升 駒 行き先」。上の段から順に進める。後手は盤を回して使う）
makePro.T = { rows: 2, tol: 40, rook: 350, min: 5, furi: 300, i: 40 }; // おまけの点の決め方
makePro.PLANS = {
  '四間飛車': ['77歩76 67歩66 28飛68', '79銀78 59玉48 48玉38 38玉28 88角77', '39銀38', '69金58 17歩16 78銀67 97歩96', '47歩46 58金47 37歩36 67銀56'],
  '三間飛車': ['77歩76 67歩66 28飛78', '79銀68 59玉48 48玉38 38玉28 88角77', '39銀38', '69金58 17歩16 68銀67 97歩96', '47歩46 58金47 37歩36 67銀56'],
  '中飛車': ['57歩56 77歩76 28飛58', '59玉48 48玉38 38玉28 88角77 79銀68', '39銀38', '56歩55 17歩16 68銀57', '57銀56 69金78 97歩96'],
  '棒銀': ['27歩26 26歩25 69金78', '39銀38 38銀27 77歩76', '27銀26 59玉68 88角77 79銀88', '26銀15 26銀35 17歩16 97歩96'],
  '矢倉': ['77歩76 79銀68 57歩56', '68銀77 39銀48 69金78 67歩66', '49金58 59玉69 58金67 88角79', '27歩26 37歩36 79角68 69玉79 79玉88 26歩25']
};
