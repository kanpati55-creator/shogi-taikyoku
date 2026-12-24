// 将棋のルールとコンピューターの思考。画面とは無関係に動く。
// マス: 0〜80（左上＝9一、右下＝1九）。先手の駒は正、後手の駒は負の数。
var Shogi = (function () {
  'use strict';
  const FU = 1, KY = 2, KE = 3, GI = 4, KI = 5, KA = 6, HI = 7, OU = 8; // 成駒は +8
  const NAMES = ['', '歩', '香', '桂', '銀', '金', '角', '飛', '玉', 'と', '成香', '成桂', '成銀', '', '馬', '龍'];
  const SFEN_CH = ' PLNSGBRK';
  // 方向: 0北 1北東 2東 3南東 4南 5南西 6西 7北西（先手から見た向き）
  const DR = [-1, -1, 0, 1, 1, 1, 0, -1], DC = [0, 1, 1, 1, 0, -1, -1, -1];
  const GOLD = [0, 1, 2, 4, 6, 7];
  const STEP = [[], [0], [], [], [0, 1, 3, 5, 7], GOLD, [], [], [0, 1, 2, 3, 4, 5, 6, 7],
    GOLD, GOLD, GOLD, GOLD, [], [0, 2, 4, 6], [1, 3, 5, 7]];
  const SLIDE = [[], [], [0], [], [], [], [1, 3, 5, 7], [0, 2, 4, 6], [], [], [], [], [], [], [1, 3, 5, 7], [0, 2, 4, 6]];
  const STEPM = STEP.map(a => a.reduce((m, d) => m | 1 << d, 0));
  const SLIDEM = SLIDE.map(a => a.reduce((m, d) => m | 1 << d, 0));

  const RAY = [], KNIGHT = [[], []], DIST = new Uint8Array(81 * 81);
  for (let s = 0; s < 81; s++) {
    const r = s / 9 | 0, c = s % 9;
    RAY.push(DR.map((dr, d) => {
      const a = [];
      for (let y = r + dr, x = c + DC[d]; y >= 0 && y < 9 && x >= 0 && x < 9; y += dr, x += DC[d]) a.push(y * 9 + x);
      return a;
    }));
    for (const side of [0, 1]) {
      const y = r + (side ? 2 : -2), a = [];
      if (y >= 0 && y < 9) for (const x of [c - 1, c + 1]) if (x >= 0 && x < 9) a.push(y * 9 + x);
      KNIGHT[side].push(a);
    }
    for (let t = 0; t < 81; t++) DIST[s * 81 + t] = Math.max(Math.abs(r - (t / 9 | 0)), Math.abs(c - t % 9));
  }

  // 局面の指紋（千日手の判定と読みの記憶に使う）。毎回同じ値になる乱数で作る。
  let seed = 20261222;
  const rnd = () => { seed ^= seed << 13; seed ^= seed >>> 17; seed ^= seed << 5; return seed | 0; };
  const ZB1 = Int32Array.from({ length: 31 * 81 }, rnd), ZB2 = Int32Array.from({ length: 31 * 81 }, rnd);
  const ZH1 = Int32Array.from({ length: 2 * 8 * 20 }, rnd), ZH2 = Int32Array.from({ length: 2 * 8 * 20 }, rnd);
  const ZS1 = rnd(), ZS2 = rnd();

  // 駒の価値（歩＝100）
  const VAL = [0, 100, 300, 340, 500, 580, 850, 1000, 0, 480, 500, 510, 560, 0, 1200, 1400];
  const HVAL = [0, 110, 320, 360, 530, 620, 930, 1100];
  // 駒の置き場所の点数
  const KING7 = [18, 45, 32, 8, -12, -4, 14, 24, 12], KING8 = [22, 32, 22, 4, -8, 0, 12, 24, 18];
  function placeBonus(t, r, c) { // 先手から見た点数
    switch (t) {
      case FU: return [0, 40, 40, 30, 14, 6, 0][r] + (c === 7 && r < 6 && r > 3 ? 8 : 0) + (c === 4 ? 3 : 0) || 0;
      case GI: return [10, 20, 25, 25, 20, 14, 10, 2, -12][r] - (c === 0 || c === 8 ? 12 : 0);
      case KI: return [-15, 0, 5, 0, -5, -4, 8, 10, 0][r] - (c === 0 || c === 8 ? 12 : 0);
      case KE: return [0, 0, 30, 15, 5, 0, 8, 0, 0][r];
      case OU: return r === 8 ? KING8[c] : r === 7 ? KING7[c] : r === 6 ? -35 : -80;
      default: return 0;
    }
  }
  const PST = new Int32Array(31 * 81);
  for (let t = 1; t < 16; t++) for (let s = 0; s < 81; s++) {
    const r = s / 9 | 0, c = s % 9;
    PST[(t + 15) * 81 + s] = VAL[t] + placeBonus(t, r, c);
    PST[(15 - t) * 81 + s] = -(VAL[t] + placeBonus(t, 8 - r, 8 - c));
  }
  // 玉との距離の点数（攻め・守り）
  const ATK = [0, 46, 32, 15, 5, 0, 0, 0, 0], DEF = [0, 26, 12, 3, 0, 0, 0, 0, 0];
  const NEAR = [0, 4, 4, 5, 9, 10, 4, 5, 0, 10, 10, 10, 10, 0, 11, 13];

  // 玉の危なさ（ヒント専用）。近くにいる攻め駒と持ち駒が増えるほど、急に大きくなる。
  const AU = [0, 3, 4, 4, 6, 7, 4, 6, 0, 7, 7, 7, 7, 0, 9, 11], AD = [0, 3, 2, 1, 0, 0, 0, 0, 0]; // 駒の強さ × 近さ
  const HU = [0, 1, 3, 3, 6, 8, 5, 9];
  function danger(units, hand, guards) {
    let h = 0;
    for (let t = 1; t < 8; t++) if (hand[t]) h += HU[t] * (hand[t] > 2 ? 2 : hand[t]);
    const v = units * (units + h * 2) / (4 + guards * 2) | 0;
    return v > 1200 ? 1200 : v;
  }

  class Position {
    constructor(sfen) {
      this.careful = false; // true のとき、玉の危なさも点数に入れる
      this.board = new Int8Array(81);
      this.hand = [new Int8Array(8), new Int8Array(8)];
      this.king = [-1, -1];
      this.side = 0; this.h1 = 0; this.h2 = 0; this.score = 0;
      this.undoStack = [];
      if (sfen) this.load(sfen);
    }
    load(sfen) {
      const [b, side, hand] = sfen.split(' ');
      b.split('/').forEach((row, r) => {
        let c = 0, plus = 0;
        for (const ch of row) {
          if (ch === '+') plus = 8;
          else if (ch >= '1' && ch <= '9') c += +ch;
          else {
            const up = ch.toUpperCase(), t = SFEN_CH.indexOf(up) + plus, white = ch !== up;
            const s = r * 9 + c++;
            this.board[s] = white ? -t : t; plus = 0;
            if (t === OU) this.king[white ? 1 : 0] = s;
          }
        }
      });
      this.side = side === 'w' ? 1 : 0;
      let n = 0;
      if (hand !== '-') for (const ch of hand) {
        if (ch >= '0' && ch <= '9') n = n * 10 + +ch;
        else { const up = ch.toUpperCase(); this.hand[ch === up ? 0 : 1][SFEN_CH.indexOf(up)] += n || 1; n = 0; }
      }
      this.refresh();
    }
    refresh() { // 指紋と点数を最初から計算
      let a = 0, b = 0, sc = 0;
      for (let s = 0; s < 81; s++) if (this.board[s]) { const i = (this.board[s] + 15) * 81 + s; a ^= ZB1[i]; b ^= ZB2[i]; sc += PST[i]; }
      for (let sd = 0; sd < 2; sd++) for (let t = 1; t < 8; t++) for (let k = 1; k <= this.hand[sd][t]; k++) {
        const i = sd * 160 + t * 20 + k; a ^= ZH1[i]; b ^= ZH2[i]; sc += sd ? -HVAL[t] : HVAL[t];
      }
      if (this.side) { a ^= ZS1; b ^= ZS2; }
      this.h1 = a; this.h2 = b; this.score = sc;
    }
    key() { return this.h1 + ':' + this.h2; }
    addHand(sd, t) { const i = sd * 160 + t * 20 + ++this.hand[sd][t]; this.h1 ^= ZH1[i]; this.h2 ^= ZH2[i]; this.score += sd ? -HVAL[t] : HVAL[t]; }
    subHand(sd, t) { const i = sd * 160 + t * 20 + this.hand[sd][t]--; this.h1 ^= ZH1[i]; this.h2 ^= ZH2[i]; this.score -= sd ? -HVAL[t] : HVAL[t]; }
    put(s, p) { const i = (p + 15) * 81 + s; this.board[s] = p; this.h1 ^= ZB1[i]; this.h2 ^= ZB2[i]; this.score += PST[i]; }
    take(s) { const i = (this.board[s] + 15) * 81 + s; this.board[s] = 0; this.h1 ^= ZB1[i]; this.h2 ^= ZB2[i]; this.score -= PST[i]; }
    make(m) {
      const to = m & 127, from = m >> 7 & 127, sd = this.side;
      const u = { m, cap: 0, h1: this.h1, h2: this.h2, score: this.score };
      if (from > 81) { this.subHand(sd, from - 81); this.put(to, sd ? 81 - from : from - 81); }
      else {
        const p = this.board[from], cap = this.board[to];
        if (cap) { u.cap = cap; this.take(to); const t = cap < 0 ? -cap : cap; if (t !== OU) this.addHand(sd, t > 8 ? t - 8 : t); }
        this.take(from);
        this.put(to, m >> 14 ? (sd ? p - 8 : p + 8) : p);
        if (p === OU || p === -OU) this.king[sd] = to;
      }
      this.side ^= 1; this.h1 ^= ZS1; this.h2 ^= ZS2;
      this.undoStack.push(u);
    }
    undo() {
      const u = this.undoStack.pop(), m = u.m, to = m & 127, from = m >> 7 & 127, sd = this.side ^= 1;
      if (from > 81) { this.hand[sd][from - 81]++; this.board[to] = 0; }
      else {
        let p = this.board[to];
        if (m >> 14) p += sd ? 8 : -8;
        this.board[from] = p; this.board[to] = u.cap;
        if (u.cap) { const t = Math.abs(u.cap); if (t !== OU) this.hand[sd][t > 8 ? t - 8 : t]--; }
        if (p === OU || p === -OU) this.king[sd] = from;
      }
      this.h1 = u.h1; this.h2 = u.h2; this.score = u.score;
    }
    makeNull() { this.undoStack.push({ m: -1, h1: this.h1, h2: this.h2, score: this.score }); this.side ^= 1; this.h1 ^= ZS1; this.h2 ^= ZS2; }
    undoNull() { const u = this.undoStack.pop(); this.side ^= 1; this.h1 = u.h1; this.h2 = u.h2; }

    attacked(sq, by) { // sq に by 側の駒が利いているか
      const b = this.board, rays = RAY[sq];
      for (let d = 0; d < 8; d++) {
        const ray = rays[d], n = ray.length, bit = 1 << (by ? d : (d + 4) % 8);
        for (let i = 0; i < n; i++) {
          let p = b[ray[i]];
          if (!p) continue;
          if (by) p = -p;
          if (p > 0 && ((SLIDEM[p] & bit) || (i === 0 && (STEPM[p] & bit)))) return true;
          break;
        }
      }
      const kn = KNIGHT[by ^ 1][sq], kp = by ? -KE : KE;
      for (let i = 0; i < kn.length; i++) if (b[kn[i]] === kp) return true;
      return false;
    }
    inCheck(sd = this.side) { return this.king[sd] >= 0 && this.attacked(this.king[sd], sd ^ 1); }

    // 動かせる手の候補（王手放置の確認は後で行う）
    gen(out, capturesOnly) {
      const b = this.board, sd = this.side, sg = sd ? -1 : 1;
      out.length = 0;
      for (let s = 0; s < 81; s++) {
        const p = b[s] * sg;
        if (p <= 0) continue;
        if (p === KE) { const k = KNIGHT[sd][s]; for (let i = 0; i < k.length; i++) if (b[k[i]] * sg <= 0) this.add(out, s, k[i], p, sd, capturesOnly); continue; }
        const st = STEP[p], sl = SLIDE[p], rays = RAY[s];
        for (let i = 0; i < st.length; i++) {
          const ray = rays[sd ? (st[i] + 4) % 8 : st[i]];
          if (ray.length && b[ray[0]] * sg <= 0) this.add(out, s, ray[0], p, sd, capturesOnly);
        }
        for (let i = 0; i < sl.length; i++) {
          const ray = rays[sd ? (sl[i] + 4) % 8 : sl[i]];
          for (let j = 0; j < ray.length; j++) {
            const q = b[ray[j]] * sg;
            if (q > 0) break;
            this.add(out, s, ray[j], p, sd, capturesOnly);
            if (q < 0) break;
          }
        }
      }
      if (capturesOnly) return out;
      const h = this.hand[sd];
      for (let t = 1; t < 8; t++) {
        if (!h[t]) continue;
        const min = t === KE ? 2 : t <= KY ? 1 : 0; // 行き所のない駒は打てない
        for (let c = 0; c < 9; c++) {
          if (t === FU) { let nifu = false; for (let r = 0; r < 9; r++) if (b[r * 9 + c] === sg) { nifu = true; break; } if (nifu) continue; }
          for (let r = 0; r < 9; r++) if (!b[r * 9 + c] && (sd ? 8 - r : r) >= min) out.push(r * 9 + c | (81 + t) << 7);
        }
      }
      return out;
    }
    add(out, from, to, p, sd, capturesOnly) {
      const cap = this.board[to] !== 0;
      const rf = from / 9 | 0, rt = to / 9 | 0, a = sd ? 8 - rf : rf, z = sd ? 8 - rt : rt;
      const can = p < 8 && p !== KI && (a < 3 || z < 3);
      const base = to | from << 7;
      if (capturesOnly) { if (cap || (can && (p === FU || p >= KA))) out.push(can && p !== GI ? base | 1 << 14 : base); return; }
      if (can) out.push(base | 1 << 14);
      if (!(z === 0 && (p === FU || p === KY)) && !(z < 2 && p === KE)) out.push(base);
    }
    isLegal(m) { // 候補の手について、王手放置と打ち歩詰めを調べる
      const sd = this.side;
      this.make(m);
      let ok = !this.inCheck(sd);
      if (ok && (m >> 7 & 127) === 81 + FU && this.inCheck()) ok = this.hasLegal();
      this.undo();
      return ok;
    }
    hasLegal() { const l = this.gen([]); for (const m of l) if (this.isLegal(m)) return true; return false; }
    legalMoves() { return this.gen([]).filter(m => this.isLegal(m)); }

    evaluate() { // 手番側から見た点数
      const b = this.board, k0 = this.king[0], k1 = this.king[1];
      let v = 0;
      for (let s = 0; s < 81; s++) {
        const p = b[s];
        if (!p) continue;
        if (p > 0) {
          const n = NEAR[p];
          v += (ATK[DIST[k1 * 81 + s]] * n + ((p >= GI && p <= KI) || (p > 8 && p < 13) ? DEF[DIST[k0 * 81 + s]] * 10 : 0)) / 10 | 0;
        } else {
          const n = NEAR[-p];
          v -= (ATK[DIST[k0 * 81 + s]] * n + ((p <= -GI && p >= -KI) || (p < -8 && p > -13) ? DEF[DIST[k1 * 81 + s]] * 10 : 0)) / 10 | 0;
        }
        const t = p > 0 ? p : -p;
        if (t === KA || t === HI || t >= 14) { // 飛車・角の働き
          const sl = SLIDE[t]; let mob = 0;
          for (let i = 0; i < 4; i++) { const ray = RAY[s][sl[i]]; for (let j = 0; j < ray.length; j++) { mob++; if (b[ray[j]]) break; } }
          v += p > 0 ? mob * 4 : -mob * 4;
        }
      }
      if (this.careful) {
        let u0 = 0, u1 = 0, g0 = 0, g1 = 0; // u: 相手玉に迫る駒、g: 自玉を守る金銀
        for (let s = 0; s < 81; s++) {
          const p = b[s];
          if (p > 0) { u0 += AU[p] * AD[DIST[k1 * 81 + s]]; if (((p >= GI && p <= KI) || (p > 8 && p < 13)) && DIST[k0 * 81 + s] < 3) g0++; }
          else if (p < 0) { u1 += AU[-p] * AD[DIST[k0 * 81 + s]]; if (((p <= -GI && p >= -KI) || (p < -8 && p > -13)) && DIST[k1 * 81 + s] < 3) g1++; }
        }
        v += danger(u0, this.hand[0], g1) - danger(u1, this.hand[1], g0);
      }
      v += this.score;
      return (this.side ? -v : v) + 10;
    }
  }

  // ---- 千日手 ----
  // 戻り値: null / 'draw' / 0か1（連続王手の千日手で反則負けになる側）
  function repetition(startSfen, moves) {
    const p = new Position(startSfen), keys = [p.key()], checks = [p.inCheck()], sides = [p.side];
    for (const m of moves) { p.make(m); keys.push(p.key()); checks.push(p.inCheck()); sides.push(p.side); }
    const last = keys.length - 1, same = [];
    for (let i = 0; i <= last; i++) if (keys[i] === keys[last]) same.push(i);
    if (same.length < 4) return null;
    for (const loser of [0, 1]) {
      let all = true;
      for (let i = same[0] + 1; i <= last; i++) if (sides[i] !== loser && !checks[i]) { all = false; break; }
      if (all) return loser;
    }
    return 'draw';
  }

  // ---- コンピューターの思考 ----
  const MATE = 30000, TTN = 1 << 19, STOP = { stop: true };
  const tables = []; // 読みの記憶。点数のつけ方が違うので、相手用とヒント用を分ける
  function think(startSfen, moves, opt) {
    const careful = !!opt.careful, tn = careful ? 1 : 0;
    if (!tables[tn]) tables[tn] = [new Int32Array(TTN), new Int32Array(TTN), new Int32Array(TTN)];
    const [ttKey, ttMove, ttInfo] = tables[tn]; // info: 点数<<16 | 深さ<<8 | 種類
    const pos = new Position(startSfen); pos.careful = careful;
    const hs1 = [pos.h1], hs2 = [pos.h2], chk = [pos.inCheck()];
    for (const m of moves) { pos.make(m); hs1.push(pos.h1); hs2.push(pos.h2); chk.push(pos.inCheck()); }
    pos.undoStack.length = 0;
    const base = hs1.length - 1;
    const now = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
    const t0 = now(); let deadline = t0 + (opt.time || 1000);
    const history = new Int32Array(1 << 15), killers = [], lists = [], scores = [];
    for (let i = 0; i < 128; i++) { killers.push([0, 0]); lists.push([]); scores.push([]); }
    let nodes = 0;

    // 最初の一手は反則にならない手だけに絞る
    let root = pos.legalMoves();
    if (!root.length) return { move: 0, score: -MATE, depth: 0, nodes: 0 };
    const safe = root.filter(m => repetition(startSfen, moves.concat(m)) !== pos.side);
    if (safe.length) root = safe;

    function order(list, sc, ply, ttm) {
      const b = pos.board, k = killers[ply];
      for (let i = 0; i < list.length; i++) {
        const m = list[i], from = m >> 7 & 127, cap = b[m & 127];
        let v;
        if (m === ttm) v = 1e9;
        else if (cap) v = 1e7 + VAL[cap < 0 ? -cap : cap] * 16 - VAL[Math.abs(b[from])] + (m >> 14 ? 3000 : 0);
        else if (m >> 14) v = 9e6;
        else if (m === k[0]) v = 8e6;
        else if (m === k[1]) v = 7e6;
        else v = history[m & 0x3fff | pos.side << 14];
        sc[i] = v;
      }
      sc.length = list.length;
    }
    function pick(list, sc, i) {
      let bi = i;
      for (let j = i + 1; j < list.length; j++) if (sc[j] > sc[bi]) bi = j;
      if (bi !== i) { const a = list[i], s = sc[i]; list[i] = list[bi]; sc[i] = sc[bi]; list[bi] = a; sc[bi] = s; }
      return list[i];
    }
    function tick() { if ((++nodes & 1023) === 0 && now() > deadline) throw STOP; }

    function quiesce(alpha, beta, ply, q) { // 駒の取り合いが落ち着くまで読む
      tick();
      const stand = pos.evaluate();
      if (stand >= beta || q > 7 || ply > 120) return stand;
      if (stand > alpha) alpha = stand;
      const list = pos.gen(lists[ply], true), sc = scores[ply], sd = pos.side;
      order(list, sc, ply, 0);
      let best = stand;
      for (let i = 0; i < list.length; i++) {
        const m = pick(list, sc, i), to = m & 127, vic = VAL[Math.abs(pos.board[to])], att = VAL[Math.abs(pos.board[m >> 7 & 127])];
        if (Math.abs(pos.board[to]) === OU) return MATE - ply;
        const gain = vic * 2 + (m >> 14 ? 300 : 0);
        if (stand + gain + 150 < alpha) continue;
        if (att > vic + 60 && pos.attacked(to, sd ^ 1)) continue;
        pos.make(m);
        if (pos.inCheck(sd)) { pos.undo(); continue; }
        const v = -quiesce(-beta, -alpha, ply + 1, q + 1);
        pos.undo();
        if (v > best) { best = v; if (v > alpha) alpha = v; if (v >= beta) break; }
      }
      return best;
    }

    function search(alpha, beta, depth, ply, canNull) {
      const g = base + ply;
      hs1[g] = pos.h1; hs2[g] = pos.h2;
      const inChk = chk[g] = pos.inCheck();
      // 同じ局面に戻ったら引き分け扱い（連続王手なら王手をかけている側の負け）
      for (let i = g - 4; i >= 0; i -= 2) if (hs1[i] === pos.h1 && hs2[i] === pos.h2) {
        let mine = true, theirs = true;
        for (let j = i + 1; j <= g; j++) if (!chk[j]) { if ((g - j) & 1) theirs = false; else mine = false; }
        return mine ? MATE - ply - 200 : theirs ? -MATE + ply + 200 : 0;
      }
      if (inChk && ply < 60) depth++;
      if (depth <= 0) return quiesce(alpha, beta, ply, 0);
      if (ply > 100) return pos.evaluate();
      tick();
      const idx = pos.h1 & (TTN - 1), pv = beta - alpha > 1;
      let ttm = 0;
      if (ttKey[idx] === pos.h2 && ttMove[idx]) {
        ttm = ttMove[idx];
        const info = ttInfo[idx], v = info >> 16, f = info & 3;
        if (!pv && (info >> 8 & 255) >= depth && Math.abs(v) < MATE - 500 && (f === 0 || (f === 1 ? v >= beta : v <= alpha))) return v;
      }
      let ev = 0;
      if (!inChk) {
        ev = pos.evaluate();
        if (canNull && !pv && depth >= 3 && ev >= beta && Math.abs(beta) < MATE - 500) {
          pos.makeNull();
          const v = -search(-beta, -beta + 1, depth - 3 - (depth > 6 ? 1 : 0), ply + 1, false);
          pos.undoNull();
          if (v >= beta) return Math.abs(v) > MATE - 500 ? beta : v;
          hs1[g] = pos.h1; hs2[g] = pos.h2; chk[g] = inChk;
        }
      }
      const fut = !inChk && depth <= 2 && Math.abs(alpha) < MATE - 500 && ev + (depth === 1 ? 250 : 550) <= alpha;
      const list = pos.gen(lists[ply], false), sc = scores[ply], sd = pos.side, a0 = alpha;
      order(list, sc, ply, ttm);
      let best = -MATE + ply, bm = 0, n = 0;
      for (let i = 0; i < list.length; i++) {
        const m = pick(list, sc, i), from = m >> 7 & 127, quiet = !pos.board[m & 127] && !(m >> 14);
        if (from < 81 && !(m >> 14)) { // 歩・角・飛が「成らない」手は読まない
          const p = Math.abs(pos.board[from]);
          if (p === FU || p === KA || p === HI) { const z = sd ? 80 - (m & 127) : m & 127, a = sd ? 80 - from : from; if (z < 27 || (p !== FU && a < 27)) continue; }
        }
        pos.make(m);
        if (pos.inCheck(sd)) { pos.undo(); continue; }
        const gives = pos.inCheck();
        if (gives && from === 81 + FU && !pos.hasLegal()) { pos.undo(); continue; } // 打ち歩詰め
        n++;
        if (fut && quiet && !gives && n > 1) { pos.undo(); if (ev > best) best = Math.min(ev, alpha); continue; }
        let v;
        if (n === 1) v = -search(-beta, -alpha, depth - 1, ply + 1, true);
        else {
          let red = 0;
          if (depth >= 3 && quiet && !gives && !inChk && n > 4) red = 1 + (n > 12 ? 1 : 0) + (n > 30 && depth > 4 ? 1 : 0);
          v = -search(-alpha - 1, -alpha, depth - 1 - red, ply + 1, true);
          if (v > alpha && red) v = -search(-alpha - 1, -alpha, depth - 1, ply + 1, true);
          if (v > alpha && v < beta) v = -search(-beta, -alpha, depth - 1, ply + 1, true);
        }
        pos.undo();
        if (v > best) { best = v; bm = m; }
        if (v > alpha) alpha = v;
        if (alpha >= beta) {
          if (quiet) {
            const k = killers[ply]; if (k[0] !== m) { k[1] = k[0]; k[0] = m; }
            const hi = m & 0x3fff | sd << 14; history[hi] += depth * depth;
            if (history[hi] > 5e6) for (let j = 0; j < history.length; j++) history[j] >>= 1;
          }
          break;
        }
      }
      if (bm) { ttKey[idx] = pos.h2; ttMove[idx] = bm; ttInfo[idx] = best << 16 | Math.min(depth, 255) << 8 | (best >= beta ? 1 : best <= a0 ? 2 : 0); }
      return best;
    }

    let bestMove = root[Math.random() * root.length | 0], bestScore = 0, done = 0;
    if (opt.noise) { // 弱いレベル・序盤: 全部の手を採点し、わざと点数をぶれさせて選ぶ
      let top = -Infinity;
      try {
        for (const m of root) {
          pos.make(m);
          const v = -search(-MATE, MATE, opt.depth - 1, 1, true);
          pos.undo();
          const w = v + (Math.random() - 0.5) * 2 * opt.noise;
          if (w > top) { top = w; bestMove = m; bestScore = v; }
        }
        done = opt.depth;
      } catch (e) { if (e !== STOP) throw e; }
      return { move: bestMove, score: bestScore, depth: done, nodes, ms: now() - t0 };
    }
    try {
      for (let d = 1; d <= (opt.depth || 40); d++) {
        let alpha = -MATE;
        const i0 = root.indexOf(bestMove); root.splice(i0, 1); root.unshift(bestMove);
        for (let i = 0; i < root.length; i++) {
          const m = root[i];
          pos.make(m);
          let v;
          if (i === 0) v = -search(-MATE, -alpha, d - 1, 1, true);
          else { v = -search(-alpha - 1, -alpha, d - 1, 1, true); if (v > alpha) v = -search(-MATE, -alpha, d - 1, 1, true); }
          pos.undo();
          if (careful && i === 0 && d > 3 && v < bestScore - 120) deadline = t0 + opt.time * 1.5; // 形勢が急に悪くなる手なら、時間を足して別の手を探す
          if (v > alpha) { alpha = v; bestMove = m; bestScore = v; }
        }
        done = d;
        if (Math.abs(bestScore) > MATE - 500 || (now() - t0) > (opt.time || 1000) * 0.6) break;
      }
    } catch (e) { if (e !== STOP) throw e; }
    return { move: bestMove, score: bestScore, depth: done, nodes, ms: now() - t0 };
  }

  // ---- 棋譜の表記 ----
  const ZEN = '１２３４５６７８９', KAN = '一二三四五六七八九';
  const sqName = s => ZEN[8 - s % 9] + KAN[s / 9 | 0];
  function moveText(pos, m, prevTo) { // 指す前の局面で呼ぶ
    const to = m & 127, from = m >> 7 & 127, where = to === prevTo ? '同　' : sqName(to);
    if (from > 81) return where + NAMES[from - 81] + '打';
    return where + NAMES[Math.abs(pos.board[from])] + (m >> 14 ? '成' : '') + '(' + (9 - from % 9) + ((from / 9 | 0) + 1) + ')';
  }

  const W = 'ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL';
  const STARTS = {
    hirate: { name: '平手', sfen: 'lnsgkgsnl/1r5b1/' + W + ' b - 1' },
    kaku: { name: '角落ち', sfen: 'lnsgkgsnl/1r7/' + W + ' w - 1' },
    hisha: { name: '飛車落ち', sfen: 'lnsgkgsnl/7b1/' + W + ' w - 1' },
    ni: { name: '二枚落ち', sfen: 'lnsgkgsnl/9/' + W + ' w - 1' },
    yon: { name: '四枚落ち', sfen: '1nsgkgsn1/9/' + W + ' w - 1' },
    roku: { name: '六枚落ち', sfen: '2sgkgs2/9/' + W + ' w - 1' }
  };
  return { Position, think, repetition, moveText, sqName, NAMES, STARTS, MATE, FU, KY, KE, GI, KI, KA, HI, OU };
})();
