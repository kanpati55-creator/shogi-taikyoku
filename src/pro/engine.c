// 「プロ」の思考。ルールの確認は src/engine.js（画面側）が行い、ここは手を選ぶだけ。
// ブラウザ用: node src/pro/build.js  /  手元の検査用: clang -O3 -mcpu=native
// 手の表し方は engine.js と同じ: to | from<<7 | 成り<<14、打つ手は from=81+駒種
#include <stdint.h>
#include "net.h"
#ifdef __wasm__
#define API(n) __attribute__((export_name(#n), used))
extern double now(void);
#else
#define API(n)
#include <time.h>
#include <stdlib.h>
#include <string.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec * 1e-6; }
#endif
typedef uint64_t u64; typedef uint16_t u16; typedef int16_t i16; typedef uint8_t u8; typedef int8_t i8;
enum { FU = 1, KY, KE, GI, KI, KA, HI, OU, TO, NY, NK, NG, X13, UM, RY, WALL = 99 };
#define MATE 30000
#define MAXPLY 100
#define TTN (1 << 18)
#define IX(s) (((s) / 9 + 2) * 11 + (s) % 9 + 1)

typedef struct { u64 key, bkey; u16 move; i8 cap, chk; u8 pc, to; u8 ns, na; i8 dirty[2], done[2]; u16 sub[2][2], add[2][2]; int ev; i16 acc[2][NH] __attribute__((aligned(16))); } St;
typedef struct { uint32_t key; u16 mv; i16 sc, ev; u8 d, b; } TE;
typedef struct {
  i8 ft[NB * NP][NH]; i16 bF[NH], w1[NL1][2 * NH]; float b1[NL1], w2[NL2][2 * NL1], b2[NL2], w3[NL2], b3; // 学んだ重み（ファイルと同じ並び）
} Net;
typedef struct {
  Net net __attribute__((aligned(16)));
  i8 B[144]; u8 hand[2][8]; int side, king[2], mirr[2]; // 盤は壁つき 13×11
  u8 S81[144], I144[81];
  float w2t[2 * NL1][NL2];
  u64 zb[32][144], zh[2][8][20], zs;
  u64 gk[1200], gb[1200]; uint32_t gh[1200]; i8 gc[1200]; int gp; // 対局開始からの局面の指紋と王手の有無
  St st[MAXPLY + 8] __attribute__((aligned(16)));
  TE tt[TTN][4]; int age;
  i16 hist[2][89][81], cont[32 * 81][32 * 81]; u16 killer[MAXPLY + 8][2], counter[32 * 81];
  u16 pv; int nodes, stop, rootDepth; double t0, hard;
  int lmr[64][64]; u16 rootm[600]; int rootn;
  int io[1024]; u64 rsd; i16 bon[1 << 15]; int rsc, rside;
  struct { u64 key; uint32_t pn, dn; u16 mv, len; } mt[1 << 17]; int mn, mlim, mdep, mstop, useMt; double mend; // 詰み探し用
} Big;
#ifdef __wasm__
#define G ((Big *)0x180000)
#else
static Big *G;
#endif

static const signed char DI[8] = {-11, -10, 1, 12, 11, 10, -1, -12}; // 0北 1北東 2東 3南東 4南 5南西 6西 7北西
static const u8 STEP[16] = {0, 1, 0, 0, 0xAB, 0xD7, 0, 0, 0xFF, 0xD7, 0xD7, 0xD7, 0xD7, 0, 0x55, 0xAA};
static const u8 SLIDE[16] = {0, 0, 1, 0, 0, 0, 0xAA, 0x55, 0, 0, 0, 0, 0, 0, 0xAA, 0x55};
static const i16 VAL[16] = {0, 90, 315, 405, 495, 540, 855, 990, 15000, 540, 540, 540, 540, 0, 945, 1395};
static inline int iabs(int x) { return x < 0 ? -x : x; }
static inline int max(int a, int b) { return a > b ? a : b; }
static inline int min(int a, int b) { return a < b ? a : b; }
static inline int pcix(int p) { return p < 0 ? 16 - p : p; }

static int attacked(int sq, int by) { // by 側の駒が利いているか
  const i8 *b = G->B;
  for (int d = 0; d < 8; d++) {
    int o = DI[d], q = sq + o, first = 1, p; while (!(p = b[q])) q += o, first = 0;
    if (p == WALL) continue; if (by) p = -p; if (p <= 0) continue;
    int bit = 1 << (by ? d : (d + 4) & 7);
    if ((SLIDE[p] & bit) || (first && (STEP[p] & bit))) return q;
  }
  int k = by ? -KE : KE, f = by ? -1 : 1; // 先手の桂は 2段下から利く
  if (b[sq + f * 21] == k) return sq + f * 21; if (b[sq + f * 23] == k) return sq + f * 23;
  return 0;
}
static inline int in_check(int sd) { return attacked(G->king[sd], sd ^ 1); }

// ---- 局面の点数 ----
// 先手の持ち駒を1つの数に詰める。引き算だけで「全種類で同じか多い」を判定できる
static const u8 HSH[8] = {0, 0, 6, 10, 14, 18, 22, 25};
#define HGAP ((1u << 5) | (1u << 9) | (1u << 13) | (1u << 17) | (1u << 21) | (1u << 24) | (1u << 27) | (1u << 31))
static inline uint32_t hpack(void) { uint32_t h = 0; for (int t = 1; t < 8; t++) h |= (uint32_t)G->hand[0][t] << HSH[t]; return h; }
static inline void remember(int g, const St *s, int chk) { G->gk[g] = s->key; G->gb[g] = s->bkey; G->gh[g] = hpack(); G->gc[g] = chk != 0; }
static inline int rel0(int s81, int persp) { return persp ? 80 - s81 : s81; }
static inline int rel(int s81, int persp) { int s = rel0(s81, persp); return G->mirr[persp] ? mir(s) : s; } // 自玉が右半分なら左右を裏返す
static inline void setmir(int sd) { G->mirr[sd] = rel0(G->S81[G->king[sd]], sd) % 9 > 4; }
static void acc_row(i16 *restrict a, const i8 *restrict w, int sg) { if (sg > 0) for (int j = 0; j < NH; j++) a[j] += w[j]; else for (int j = 0; j < NH; j++) a[j] -= w[j]; }
static void refresh(St *s, int p) {
  i16 *a = s->acc[p]; for (int j = 0; j < NH; j++) a[j] = G->net.bF[j];
  int ko = rel(G->S81[G->king[p]], p), ke = rel(G->S81[G->king[p ^ 1]], p); const i8(*w)[NH] = G->net.ft + king_bucket(ko) * NP;
  acc_row(a, w[F_KOWN + ko], 1); acc_row(a, w[F_KOPP + ke], 1);
  for (int i = 0; i < 81; i++) { int q = G->B[G->I144[i]]; if (!q || q == OU || q == -OU) continue; int c = q < 0; acc_row(a, w[FB(c ^ p, iabs(q), rel(i, p))], 1); }
  for (int c = 0; c < 2; c++) for (int t = 1; t < 8; t++) for (int n = 1; n <= G->hand[c][t]; n++) acc_row(a, w[FHAND(c ^ p, t, n)], 1);
  s->done[p] = 1;
}
static void update(St *s, int p, int ply) {
  int j = 0; while (!s[-j].done[p]) { if (s[-j].dirty[p] || j == ply) { refresh(s, p); return; } j++; }
  int ko = rel(G->S81[G->king[p]], p); const i8(*w)[NH] = G->net.ft + king_bucket(ko) * NP;
  for (j--; j >= 0; j--) {
    St *n = s - j; const i16 *restrict a = n[-1].acc[p]; i16 *restrict o = n->acc[p];
    const i8 *restrict x = w[n->sub[p][0]], *restrict y = w[n->add[p][0]];
    if (n->ns == 2) { const i8 *restrict x2 = w[n->sub[p][1]], *restrict y2 = w[n->add[p][1]]; for (int i = 0; i < NH; i++) o[i] = a[i] - x[i] + y[i] - x2[i] + y2[i]; }
    else for (int i = 0; i < NH; i++) o[i] = a[i] - x[i] + y[i];
    n->done[p] = 1;
  }
}
// 大差になると学んだ点数は頭打ちになり、どの手も同じに見える。そこで「相手の玉にどれだけ迫ったか」を足して、寄せの手を選べるようにする
#ifndef FKING
#define FKING 250
#endif
#ifndef FFROM
#define FFROM 700
#endif
static int finish(void) {
  static const i8 near[16] = {0, 6, 8, 10, 16, 18, 14, 14, 0, 18, 17, 17, 17, 0, 24, 26}; static const u8 hnd[8] = {0, 2, 5, 6, 12, 14, 10, 12};
  int kp[2] = {0, 0};
  for (int s = 0; s < 81; s++) {
    int p = G->B[G->I144[s]]; if (!p) continue; int c = p < 0, t = c ? -p : p; if (t == OU) continue;
    int k = G->S81[G->king[c ^ 1]], dr = iabs(k / 9 - s / 9), dc = iabs(k % 9 - s % 9), d = dr > dc ? dr : dc; if (d <= 3) kp[c] += near[t] * (4 - d) / 2;
  }
  for (int c = 0; c < 2; c++) { for (int t = 1; t < 8; t++) { kp[c] += hnd[t] * min(G->hand[c][t], 2); }
    for (int d = 0; d < 8; d++) { int q = G->king[c ^ 1] + DI[d], b = G->B[q]; if (b == WALL || (b && (b < 0) == (c ^ 1)) || attacked(q, c)) kp[c] += 9; } } // 逃げ道のせまさ
  int e = (kp[0] - kp[1]) * FKING / 40; return G->side ? -e : e;
}
static int evaluate(int ply) { // 手番側から見た点数（歩1枚がおよそ100）
  St *s = G->st + ply; if (!s->done[0]) update(s, 0, ply); if (!s->done[1]) update(s, 1, ply);
  i16 h[2 * NH] __attribute__((aligned(16)));
  for (int p = 0; p < 2; p++) { const i16 *restrict a = s->acc[p ^ G->side]; i16 *restrict o = h + p * NH; for (int j = 0; j < NH; j++) { i16 v = a[j] < 0 ? 0 : a[j]; o[j] = v > 127 ? 127 : v; } }
  float q[2 * NL1], z[NL2]; for (int i = 0; i < NL2; i++) z[i] = G->net.b2[i];
  for (int i = 0; i < NL1; i++) {
    const i16 *restrict w = G->net.w1[i]; int t = 0; for (int j = 0; j < 2 * NH; j++) t += w[j] * h[j];
    float x = t * (1.f / (1024 * 127)) + G->net.b1[i], y = x * x; q[i] = x < 0 ? 0 : x > 1 ? 1 : x; q[NL1 + i] = y > 1 ? 1 : y;
  }
  for (int k = 0; k < 2 * NL1; k++) { float x = q[k]; if (x == 0) continue; const float *restrict w = G->w2t[k]; for (int i = 0; i < NL2; i++) z[i] += w[i] * x; }
  float o = G->net.b3; for (int i = 0; i < NL2; i++) { float x = z[i] < 0 ? 0 : z[i] > 1 ? 1 : z[i]; o += x * G->net.w3[i]; }
  int v = (int)(o * 600), a = iabs(v); if (a > FFROM) v += finish() * min(a - FFROM, 500) / 500; return v > 9000 ? 9000 : v < -9000 ? -9000 : v;
}

// ---- 指す・戻す ----
static void put(int i, int p) { G->B[i] = p; }
static void do_move(int m, int ply) { // st[ply] → st[ply+1]
  St *o = G->st + ply, *n = o + 1; int sd = G->side, to = m & 127, fr = m >> 7 & 127, ti = G->I144[to]; u64 k = o->key ^ G->zs, hk = 0;
  n->move = m; n->cap = 0; n->dirty[0] = n->dirty[1] = n->done[0] = n->done[1] = 0; n->ns = 1; n->to = to; n->ev = 32000;
  if (fr > 81) {
    int t = fr - 81, c = G->hand[sd][t]--; hk = G->zh[sd][t][c]; k ^= hk; int p = sd ? -t : t; put(ti, p); k ^= G->zb[pcix(p)][ti]; n->pc = pcix(p);
    for (int q = 0; q < 2; q++) { n->sub[q][0] = FHAND(sd ^ q, t, c); n->add[q][0] = FB(sd ^ q, t, rel(to, q)); }
  } else {
    int fi = G->I144[fr], p = G->B[fi], cp = G->B[ti], t = iabs(p), np = m >> 14 ? (sd ? p - 8 : p + 8) : p, nt = iabs(np);
    if (cp) {
      int ct = iabs(cp), r = ct > 8 ? ct - 8 : ct, c = ++G->hand[sd][r]; n->cap = cp; n->ns = 2; hk = G->zh[sd][r][c]; k ^= G->zb[pcix(cp)][ti] ^ hk;
      for (int q = 0; q < 2; q++) { n->sub[q][1] = FB(sd ^ 1 ^ q, ct, rel(to, q)); n->add[q][1] = FHAND(sd ^ q, r, c); }
    }
    put(fi, 0); put(ti, np); k ^= G->zb[pcix(p)][fi] ^ G->zb[pcix(np)][ti]; n->pc = pcix(np);
    if (t == OU) {
      int mo = G->mirr[sd], a = rel(fr, sd); G->king[sd] = ti; setmir(sd); int b = rel(to, sd);
      if (mo != G->mirr[sd] || king_bucket(a) != king_bucket(b)) n->dirty[sd] = 1; n->sub[sd][0] = F_KOWN + a; n->add[sd][0] = F_KOWN + b;
      n->sub[sd ^ 1][0] = F_KOPP + rel(fr, sd ^ 1); n->add[sd ^ 1][0] = F_KOPP + rel(to, sd ^ 1);
    } else for (int q = 0; q < 2; q++) { n->sub[q][0] = FB(sd ^ q, t, rel(fr, q)); n->add[q][0] = FB(sd ^ q, nt, rel(to, q)); }
  }
  n->key = k; n->bkey = o->bkey ^ (k ^ o->key ^ hk); G->side ^= 1;
}
static void undo_move(int ply) { // st[ply+1] を取り消す
  St *n = G->st + ply + 1; int m = n->move, sd = G->side ^= 1, to = m & 127, fr = m >> 7 & 127, ti = G->I144[to];
  if (fr > 81) { G->hand[sd][fr - 81]++; put(ti, 0); return; }
  int p = G->B[ti], fi = G->I144[fr]; if (m >> 14) p += sd ? 8 : -8;
  put(fi, p); put(ti, n->cap); if (n->cap) { int c = iabs(n->cap); G->hand[sd][c > 8 ? c - 8 : c]--; }
  if (p == OU || p == -OU) G->king[sd] = fi, setmir(sd);
}
static void do_null(int ply) { St *o = G->st + ply, *n = o + 1; n->key = o->key ^ G->zs; n->bkey = o->bkey ^ G->zs; n->move = 0; n->cap = 0; n->pc = 0; n->to = 0; n->ev = 32000; G->side ^= 1;
  for (int p = 0; p < 2; p++) { if (!o->done[p]) update(o, p, ply); n->done[p] = 1; n->dirty[p] = 0; for (int j = 0; j < NH; j++) n->acc[p][j] = o->acc[p][j]; } }

// ---- 手を作る ---- mode: 1=取る手と大きな成り 2=静かな手 3=全部。tgt があれば玉以外はその升だけ
static int gen(u16 *out, int mode, const i8 *tgt) {
  const i8 *b = G->B; int sd = G->side, sg = sd ? -1 : 1, n = 0;
  for (int s = 0; s < 81; s++) {
    int i = G->I144[s], p = b[i] * sg; if (p <= 0) continue;
    int rf = sd ? 8 - s / 9 : s / 9, prom = p < 8 && p != KI;
#define ADD(j) { int c = b[j] * sg; if (c <= 0 && (!tgt || p == OU || tgt[j])) { int t = G->S81[j], z = sd ? 8 - t / 9 : t / 9, bm = t | s << 7; \
      if (prom && (rf < 3 || z < 3)) { int big = p == FU || p >= KA; if (c || big ? mode & 1 : mode & 2) out[n++] = bm | 1 << 14; \
        if (!big && !(p == KY && z < 2) && !(p == KE && z < 2) && (c ? mode & 1 : mode & 2)) out[n++] = bm; } \
      else if (c ? mode & 1 : mode & 2) out[n++] = bm; } }
    if (p == KE) { int k1 = i - sg * 21, k2 = i - sg * 23; if (b[k1] != WALL) ADD(k1); if (b[k2] != WALL) ADD(k2); continue; }
    int st = STEP[p], sl = SLIDE[p];
    for (int d = 0; d < 8; d++) {
      if (!((st | sl) >> d & 1)) continue; int o = DI[d] * sg, j = i + o;
      if (sl >> d & 1) { while (!b[j]) { ADD(j); j += o; } if (b[j] != WALL) ADD(j); } else if (b[j] != WALL) ADD(j);
    }
  }
  if (!(mode & 2)) return n;
  const u8 *h = G->hand[sd]; int any = 0, nf = 0; for (int t = 1; t < 8; t++) any |= h[t]; if (!any) return n;
  if (h[FU]) for (int s = 0; s < 81; s++) if (b[G->I144[s]] == sg) nf |= 1 << s % 9;
  for (int s = 0; s < 81; s++) {
    int i = G->I144[s]; if (b[i] || (tgt && !tgt[i])) continue; int z = sd ? 8 - s / 9 : s / 9;
    for (int t = 7; t > 0; t--) { if (!h[t] || (t <= KY && z < 1) || (t == KE && z < 2) || (t == FU && nf >> s % 9 & 1)) continue; out[n++] = s | (81 + t) << 7; }
  }
  return n;
}
static int gen_evasions(u16 *out, int chk) { // chk: 王手している駒の升
  i8 tgt[144]; for (int i = 0; i < 144; i++) tgt[i] = 0; int sd = G->side, k = G->king[sd];
  tgt[chk] = 1; for (int d = 0; d < 8; d++) { int j = k + DI[d]; while (!G->B[j]) j += DI[d]; if (j == chk) for (j = k + DI[d]; j != chk; j += DI[d]) tgt[j] = 1; }
  return gen(out, 3, tgt);
}
static int has_evasion(int ply) { // 直前の歩打ちが詰み（反則）でないか
  u16 l[600]; int c = in_check(G->side); if (!c) return 1; int n = gen_evasions(l, c), sd = G->side;
  for (int i = 0; i < n; i++) { do_move(l[i], ply); int ok = !in_check(sd); undo_move(ply); if (ok) return 1; }
  return 0;
}
static int pseudo(int m) { // 記憶から出した手が今の局面で指せるか
  int sd = G->side, sg = sd ? -1 : 1, to = m & 127, fr = m >> 7 & 127; if (!m || to > 80) return 0; int ti = G->I144[to]; const i8 *b = G->B; int z = sd ? 8 - to / 9 : to / 9;
  if (fr > 81) { int t = fr - 81; if (t > 7 || !G->hand[sd][t] || b[ti] || m >> 14 || (t <= KY && z < 1) || (t == KE && z < 2)) return 0; if (t == FU) for (int r = 0; r < 9; r++) if (b[G->I144[r * 9 + to % 9]] == sg) return 0; return 1; }
  if (fr > 80) return 0; int fi = G->I144[fr], p = b[fi] * sg; if (p <= 0 || b[ti] * sg > 0) return 0;
  int rf = sd ? 8 - fr / 9 : fr / 9; if (m >> 14 && (p > 7 || p == KI || (rf > 2 && z > 2))) return 0;
  if (!(m >> 14) && ((p <= KY && z < 1) || (p == KE && z < 2))) return 0;
  if (p == KE) return ti == fi - sg * 21 || ti == fi - sg * 23;
  for (int d = 0; d < 8; d++) { int o = DI[d] * sg; if (STEP[p] >> d & 1 && fi + o == ti) return 1; if (SLIDE[p] >> d & 1) { int j = fi + o; while (!b[j] && j != ti) j += o; if (j == ti) return 1; } }
  return 0;
}
static int lva(int sq, int by) { // いちばん安い攻め駒の升
  const i8 *b = G->B; int best = 0, bv = 99999;
  for (int d = 0; d < 8; d++) { int o = DI[d], q = sq + o, first = 1, p; while (!(p = b[q])) q += o, first = 0; if (p == WALL) continue; if (by) p = -p; if (p <= 0) continue;
    int bit = 1 << (by ? d : (d + 4) & 7); if (((SLIDE[p] & bit) || (first && (STEP[p] & bit))) && VAL[p] < bv) bv = VAL[p], best = q; }
  int k = by ? -KE : KE, f = by ? -1 : 1; if (VAL[KE] < bv) { if (b[sq + f * 21] == k) return sq + f * 21; if (b[sq + f * 23] == k) return sq + f * 23; }
  return best;
}
static int see(int m) { // その升での取り合いの損得
  int to = G->I144[m & 127], fr = m >> 7 & 127, sd = G->side, g[40], n = 0, sv[40], sq[40]; i8 *b = G->B; int cap = iabs(b[to]);
  g[0] = VAL[cap]; int t; if (fr > 81) t = fr - 81; else { int fi = G->I144[fr]; t = iabs(b[fi]); if (m >> 14) { g[0] += VAL[t + 8] - VAL[t]; t += 8; } sq[0] = fi; sv[0] = b[fi]; b[fi] = 0; n = 1; }
  int k = 1, s = sd ^ 1, rm = n;
  while (k < 32) { int a = lva(to, s); if (!a) break; int p = iabs(b[a]); if (p == OU && lva(to, s ^ 1)) { i8 q = b[a]; b[a] = 0; int x = lva(to, s ^ 1); b[a] = q; if (x) break; }
    g[k] = VAL[t] - g[k - 1]; sq[rm] = a; sv[rm++] = b[a]; b[a] = 0; t = p; s ^= 1; k++; }
  while (rm--) b[sq[rm]] = sv[rm];
  while (--k) g[k - 1] = -max(-g[k - 1], g[k]);
  return g[0];
}

// ---- 読み ----
static inline TE *tt_probe(u64 key) { TE *e = G->tt[key & (TTN - 1)]; uint32_t k = key >> 32; for (int i = 0; i < 4; i++) if (e[i].key == k && e[i].b) return e + i; return 0; }
static void tt_store(u64 key, int mv, int sc, int ev, int d, int b, int ply) {
  if (sc > MATE - 500) sc += ply; else if (sc < -MATE + 500) sc -= ply;
  TE *e = G->tt[key & (TTN - 1)], *r = e; uint32_t k = key >> 32;
  for (int i = 0; i < 4; i++) { if (e[i].key == k || !e[i].b) { r = e + i; break; } if (e[i].d + ((e[i].b >> 2) == G->age ? 40 : 0) < r->d + ((r->b >> 2) == G->age ? 40 : 0)) r = e + i; }
  if (r->key == k && r->b && b != 3 && r->d > d + 3 && (r->b >> 2) == G->age) { if (mv) r->mv = mv; return; }
  if (!mv && r->key == k) mv = r->mv;
  r->key = k; r->mv = mv; r->sc = sc; r->ev = ev; r->d = d; r->b = b | G->age << 2;
}
static int tick(void) { if ((++G->nodes & 1023) == 0 && now() > G->hard) G->stop = 1; return G->stop; }
#ifndef WORSE
#define WORSE 300 // 同じ盤面に、持ち駒だけ損して戻ったときに引く点数（損して先送りするだけの手順を防ぐ）
#endif
static int rep(int ply, int *out) { // 同じ局面の繰り返し。連続王手は王手側の負け
  int g = G->gp + ply; u64 k = G->st[ply].key, bk = G->st[ply].bkey;
  for (int i = g - 4; i >= 0 && i >= g - 60; i -= 2) if (G->gb[i] == bk) {
    if (G->gk[i] != k) { uint32_t a = G->gh[g], b = G->gh[i]; int up = a > b && !((a - b) & HGAP), dn = b > a && !((b - a) & HGAP); if (!up && !dn) continue; int w = up ? 1 : 0, sg = G->side == w ? 1 : -1, v = sg * evaluate(ply) - WORSE, now = G->rsc == 32000 ? 32000 : (G->rside == w ? G->rsc : -G->rsc) - 120;
      *out = sg * min(v, now); return 1; } // 損をした側(w)から見て、いまの形勢より必ず悪い点にする
    int mine = 1, th = 1; for (int j = i + 1; j <= g; j++) if (!G->gc[j]) { if ((g - j) & 1) th = 0; else mine = 0; }
    *out = mine ? MATE - ply - 200 : th ? -MATE + ply + 200 : 0; return 1; }
  return 0;
}
#define PCTO(s) ((s)->pc * 81 + (s)->to)
static inline int hscore(int m, int ply) {
  St *s = G->st + ply; int fr = m >> 7 & 127, sd = G->side, p = fr > 81 ? fr - 81 : iabs(G->B[G->I144[fr]]), x = ((sd ? 16 : 0) + p + (m >> 14 ? 8 : 0)) * 81 + (m & 127);
  int v = G->hist[sd][fr][m & 127]; if (ply > 0 && s->pc) v += G->cont[PCTO(s)][x]; if (ply > 1 && s[-1].pc) v += G->cont[PCTO(s - 1)][x]; return v;
}
static inline void bump(i16 *h, int b) { *h += b - *h * iabs(b) / 16384; }
static void hupdate(int m, int ply, int b) {
  St *s = G->st + ply; int fr = m >> 7 & 127, sd = G->side, p = fr > 81 ? fr - 81 : iabs(G->B[G->I144[fr]]), x = ((sd ? 16 : 0) + p + (m >> 14 ? 8 : 0)) * 81 + (m & 127);
  bump(&G->hist[sd][fr][m & 127], b); if (ply > 0 && s->pc) bump(&G->cont[PCTO(s)][x], b); if (ply > 1 && s[-1].pc) bump(&G->cont[PCTO(s - 1)][x], b);
}
static int pick(u16 *l, int *sc, int i, int n) { int b = i; for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j; int m = l[b], s = sc[b]; l[b] = l[i]; sc[b] = sc[i]; l[i] = m; sc[i] = s; return m; }
static inline int capscore(int m) { int fr = m >> 7 & 127; return VAL[iabs(G->B[G->I144[m & 127]])] * 16 - VAL[iabs(G->B[G->I144[fr]])] + (m >> 14 ? 4000 : 0); }
static inline int is_quiet(int m) { int fr = m >> 7 & 127; if (fr > 81) return 1; if (G->B[G->I144[m & 127]]) return 0; if (!(m >> 14)) return 1; int p = iabs(G->B[G->I144[fr]]); return !(p == FU || p >= KA); }

static int qsearch(int al, int be, int ply, int qd) {
  if (tick()) return 0; int g = G->gp + ply; St *s = G->st + ply; int sd = G->side, chk = in_check(sd), r; remember(g, s, chk);
  if (rep(ply, &r)) return r; if (ply >= MAXPLY - 2) return chk ? 0 : evaluate(ply);
  TE *e = tt_probe(s->key); int ttm = 0; if (e) { ttm = e->mv; int v = e->sc; if (v > MATE - 500) v -= ply; else if (v < -MATE + 500) v += ply; int b = e->b & 3; if (be - al == 1 && (b == 3 || (b == 1 ? v >= be : v <= al))) return v; }
  int best = -MATE + ply, stand = -MATE; u16 l[600]; int sc[600], n, bm = 0, a0 = al;
  if (!chk) { stand = e && e->ev != 32000 ? e->ev : evaluate(ply); s->ev = stand; best = stand; if (best >= be) { if (!e) tt_store(s->key, 0, best, stand, 0, 1, ply); return best; } if (best > al) al = best; n = gen(l, 1, 0); }
  else n = gen_evasions(l, chk);
  for (int i = 0; i < n; i++) sc[i] = l[i] == ttm ? 1 << 28 : chk && is_quiet(l[i]) ? hscore(l[i], ply) - 100000 : capscore(l[i]);
  int cnt = 0;
  for (int i = 0; i < n; i++) {
    int m = pick(l, sc, i, n);
    if (!chk) { int gain = VAL[iabs(G->B[G->I144[m & 127]])]; if (m >> 14) { int t = iabs(G->B[G->I144[m >> 7 & 127]]); gain += VAL[t + 8] - VAL[t]; } if (stand + gain * 3 / 2 + 180 <= al) { best = max(best, min(al, stand + gain * 3 / 2 + 180)); continue; } if (see(m) < 0) continue; }
    else if (cnt > 2 && best > -MATE + 500 && is_quiet(m)) continue;
    do_move(m, ply); if (in_check(sd)) { undo_move(ply); continue; }
    if ((m >> 7) == 81 + FU && !has_evasion(ply + 1)) { undo_move(ply); continue; }
    cnt++; int v = -qsearch(-be, -al, ply + 1, qd + 1); undo_move(ply); if (G->stop) return 0;
    if (v > best) { best = v; if (v > al) { al = v; bm = m; if (v >= be) break; } }
  }
  tt_store(s->key, bm, best, chk ? 32000 : stand, 0, best >= be ? 1 : best > a0 ? 3 : 2, ply);
  return best;
}
static void mate_(int ply, int or, uint32_t pt, uint32_t dt, uint32_t *rp, uint32_t *rd);
static inline int mfind(u64 k);
static int search(int al, int be, int d, int ply, int cut, int skip) {
  if (d <= 0) return qsearch(al, be, ply, 0);
  if (tick()) return 0; int g = G->gp + ply, sd = G->side, pv = be - al > 1, r; St *s = G->st + ply;
  int chk = in_check(sd); remember(g, s, chk);
  if (ply) { if (!skip && rep(ply, &r)) return r; if (ply >= MAXPLY - 2) return chk ? 0 : evaluate(ply); al = max(al, -MATE + ply); be = min(be, MATE - ply - 1); if (al >= be) return al; }
  if (ply && !chk && !skip && G->useMt) { int h = mfind(s->key); if (h >= 0 && G->mt[h].pn == 0 && G->mt[h].mv) return MATE - ply - G->mt[h].len; } // 詰み探しで詰みとわかっている局面
  TE *e = skip ? 0 : tt_probe(s->key); int ttm = e ? e->mv : 0, tsc = 0, tb = 0, td = 0;
  if (e) { tsc = e->sc; tb = e->b & 3; td = e->d; if (tsc > MATE - 500) tsc -= ply; else if (tsc < -MATE + 500) tsc += ply; if (!pv && td >= d && (tb == 3 || (tb == 1 ? tsc >= be : tsc <= al))) return tsc; }
  if (ttm && !pseudo(ttm)) ttm = 0;
  int ev = 32000, imp = 0;
  if (!chk) {
    ev = s->ev = skip ? s->ev : e && e->ev != 32000 ? e->ev : evaluate(ply);
    imp = ply > 1 && s[-2].ev != 32000 ? ev > s[-2].ev : 1; int e2 = ev; if (e && (tb == 3 || (tb == 1 ? tsc > ev : tsc < ev)) && iabs(tsc) < MATE - 500) e2 = tsc;
    if (!pv && !skip && iabs(be) < MATE - 500) {
      if (d <= 8 && e2 - 95 * (d - imp) >= be && e2 < 8000) return e2;
      if (d <= 3 && e2 + 280 * d + 150 <= al) { int v = qsearch(al, al + 1, ply, 0); if (v <= al) return v; }
      if (d >= 3 && e2 >= be && ev >= be - 20 * d && ply && s->move) {
        int R = 3 + d / 4 + min((e2 - be) / 220, 3); do_null(ply); int v = -search(-be, -be + 1, d - R, ply + 1, !cut, 0); G->side ^= 1; if (G->stop) return 0;
        remember(g, s, 0); if (v >= be) { if (v > MATE - 500) v = be; if (d < 12) return v; int w = search(be - 1, be, d - R, ply, 0, 1 << 15); if (w >= be) return v; }
      }
    }
  } else s->ev = 32000;
  if (!ttm && d >= 4 && !skip) d--;
  G->killer[ply + 2][0] = G->killer[ply + 2][1] = 0;
  u16 l[600], qs[64], bad[64]; int sc[600], n = 0, i = 0, nq = 0, nb = 0, bi = 0, stage = 0, cnt = 0, best = -MATE + ply, bm = 0, a0 = al, skipq = 0;
  u16 *kl = G->killer[ply]; int k3 = ply && s->pc ? G->counter[PCTO(s)] : 0;
  for (;;) {
    int m = 0;
    if (ply == 0) { if (i >= G->rootn) break; m = G->rootm[i++]; }
    else {
      if (stage == 0) { stage = 1; if (ttm && ttm != skip) m = ttm; else continue; }
      else if (stage == 1) { if (chk) { n = gen_evasions(l, chk); for (int j = 0; j < n; j++) sc[j] = is_quiet(l[j]) ? hscore(l[j], ply) : capscore(l[j]) + 100000; stage = 6; } else { n = gen(l, 1, 0); for (int j = 0; j < n; j++) sc[j] = capscore(l[j]); stage = 2; } i = 0; continue; }
      else if (stage == 2) { if (i >= n) { stage = 3; i = 0; continue; } m = pick(l, sc, i, n); i++; if (m == ttm || m == skip) continue; if (see(m) < 0) { if (nb < 64) bad[nb++] = m; continue; } }
      else if (stage == 3) { if (i >= 3 || skipq) { stage = 4; continue; } m = i < 2 ? kl[i] : k3; i++; if (!m || m == ttm || m == skip || (i == 3 && (m == kl[0] || m == kl[1])) || !pseudo(m) || !is_quiet(m)) continue; }
      else if (stage == 4) { stage = 5; i = n = 0; if (!skipq) { n = gen(l, 2, 0); for (int j = 0; j < n; j++) sc[j] = hscore(l[j], ply); } continue; }
      else if (stage == 5) { if (i >= n || skipq) { stage = 7; continue; } m = pick(l, sc, i, n); i++; if (m == ttm || m == skip || m == kl[0] || m == kl[1] || m == k3) continue; }
      else if (stage == 6) { if (i >= n) break; m = pick(l, sc, i, n); i++; if (m == ttm || m == skip) continue; }
      else { if (bi >= nb) break; m = bad[bi++]; }
    }
    int quiet = is_quiet(m), hs = quiet ? hscore(m, ply) : 0, ext = 0, nd = d - 1;
    // 良い手がほかに1つしかない局面は深く読む
    if (ply && m == ttm && !skip && d >= 7 && tb != 2 && td >= d - 3 && iabs(tsc) < MATE - 500 && ply < G->rootDepth * 2) { int sb = tsc - 2 * d, v = search(sb - 1, sb, (d - 1) / 2, ply, cut, m); remember(g, s, chk); if (G->stop) return 0; if (v < sb) ext = 1; else if (sb >= be) return sb; }
    int lr = G->lmr[min(d, 63)][min(cnt + 1, 63)];
    if (ply && best > -MATE + 500 && !chk) { // 見込みのうすい手を省く
      int ld = max(nd - lr / 1024, 0);
      if (quiet) { if (cnt >= (4 + d * d) * 2 / (2 - imp) && d <= 8) { skipq = 1; } if (skipq) continue; if (ld <= 6 && ev + 130 + 110 * ld + hs / 200 <= al) { continue; } if (ld <= 5 && hs < -4000 * d) continue; if (ld <= 7 && see(m) < -35 * ld * ld) continue; }
      else if (d <= 6 && see(m) < -110 * d) continue;
    }
    do_move(m, ply); if (in_check(sd)) { undo_move(ply); continue; }
    if ((m >> 7) == 81 + FU && !has_evasion(ply + 1)) { undo_move(ply); continue; }
    int gives = in_check(G->side); if (gives && !ext && ply < G->rootDepth * 2 && (d < 4 || pv)) { undo_move(ply); int ok = see(m) >= 0; do_move(m, ply); if (ok) ext = 1; }
    cnt++; if (quiet && nq < 64) qs[nq++] = m; nd += ext; int v;
    int bo = ply ? 0 : G->bon[m]; al -= bo; be -= bo; // 最初の一手だけ、作戦の手におまけの点を付ける
    if (cnt == 1) v = -search(-be, -al, nd, ply + 1, pv ? 0 : !cut, 0);
    else {
      int R = 0; if (d >= 3 && cnt > (pv ? 3 : 1)) { R = lr; if (!quiet) R = R / 2; if (pv) R -= 1024; if (cut) R += 1024; if (!imp) R += 512; if (chk || gives) R -= 1024; if (m == kl[0] || m == kl[1]) R -= 1024; R -= hs / 8; R /= 1024; R = max(0, min(R, nd - 1)); }
      v = -search(-al - 1, -al, nd - R, ply + 1, 1, 0); if (v > al && R) v = -search(-al - 1, -al, nd, ply + 1, !cut, 0);
      if (v > al && v < be) v = -search(-be, -al, nd, ply + 1, 0, 0);
    }
    al += bo; be += bo; if (iabs(v) < MATE - 500) v += bo;
    undo_move(ply); if (G->stop) return 0;
    if (v > best) { best = v; if (v > al) { al = v; bm = m; if (!ply) { G->pv = m; G->io[2] = v; } } }
    if (al >= be) {
      if (quiet) { int b = min(160 * d - 80, 1800); if (kl[0] != m) kl[1] = kl[0], kl[0] = m; if (ply && s->pc) G->counter[PCTO(s)] = m; hupdate(m, ply, b); for (int j = 0; j < nq; j++) if (qs[j] != m) hupdate(qs[j], ply, -b); }
      break;
    }
  }
  if (!cnt && skip) return al; if (!cnt && !chk && best < -MATE + 500 && ply && skipq) return al;
  if (!skip) tt_store(s->key, bm, best, chk ? 32000 : ev, d, best >= be ? 1 : best > a0 ? 3 : 2, ply);
  return best;
}

// ---- 外から呼ぶ関数 ----
API(io) int *io_ptr(void) { return G->io; }
API(netptr) void *net_ptr(void) { return &G->net; }
#define rs (G->rsd)
static u64 rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static float ln(float x) { float y = 0; while (x > 1.5f) x /= 1.5f, y += .405465f; x -= 1; return y + x - x * x / 2 + x * x * x / 3 - x * x * x * x / 4; }
API(init) void init(void) {
  rs = 0x9E3779B97F4A7C15ULL; for (int s = 0; s < 81; s++) G->I144[s] = IX(s), G->S81[IX(s)] = s;
  for (int i = 0; i < 32; i++) for (int j = 0; j < 144; j++) G->zb[i][j] = rnd(); for (int i = 0; i < 2; i++) for (int j = 0; j < 8; j++) for (int k = 0; k < 20; k++) G->zh[i][j][k] = rnd(); G->zs = rnd();
  for (int i = 0; i < NL2; i++) for (int j = 0; j < 2 * NL1; j++) G->w2t[j][i] = G->net.w2[i][j];
  for (int d = 1; d < 64; d++) for (int n = 1; n < 64; n++) G->lmr[d][n] = (int)((.55f + ln(d) * ln(n) / 2.1f) * 1024);
}
API(setup) void setup(void) { // io[0..80]=盤, io[81..96]=持ち駒, io[97]=手番
  for (int i = 0; i < 144; i++) G->B[i] = WALL; for (int s = 0; s < 81; s++) { int p = G->io[s]; G->B[IX(s)] = p; if (p == OU) G->king[0] = IX(s); if (p == -OU) G->king[1] = IX(s); }
  for (int c = 0; c < 2; c++) for (int t = 0; t < 8; t++) G->hand[c][t] = G->io[81 + c * 8 + t]; G->side = G->io[97]; setmir(0); setmir(1);
  u64 k = G->side ? G->zs : 0; for (int s = 0; s < 81; s++) { int p = G->io[s]; if (p) k ^= G->zb[pcix(p)][IX(s)]; }
  for (int c = 0; c < 2; c++) for (int t = 1; t < 8; t++) for (int n = 1; n <= G->hand[c][t]; n++) k ^= G->zh[c][t][n];
  St *s = G->st; s->key = k; { u64 h = 0; for (int c = 0; c < 2; c++) for (int t = 1; t < 8; t++) for (int n = 1; n <= G->hand[c][t]; n++) h ^= G->zh[c][t][n]; s->bkey = k ^ h; } s->done[0] = s->done[1] = 0; s->pc = 0; s->to = 0; s->move = 1; s->ev = 32000; G->gp = 0; remember(0, s, in_check(G->side));
}
API(push) void push(int m) { do_move(m, 0); St *a = G->st, *b = a + 1; a->key = b->key; a->bkey = b->bkey; a->done[0] = a->done[1] = 0; a->pc = b->pc; a->to = b->to; a->ev = 32000; if (G->gp < 1050) G->gp++; remember(G->gp, a, in_check(G->side)); }
API(clear) void clear_all(void) { for (int i = 0; i < TTN; i++) for (int j = 0; j < 4; j++) G->tt[i][j].b = 0; for (int i = 0; i < 2 * 89 * 81; i++) (&G->hist[0][0][0])[i] = 0; for (int i = 0; i < 32 * 81 * 32 * 81; i++) (&G->cont[0][0])[i] = 0; for (int i = 0; i < 32 * 81; i++) G->counter[i] = 0; }
// 手 m におまけの点 v を付ける。m=0 で全部消す
API(bonus) void bonus(int m, int v) { if (m) G->bon[m & 32767] = v; else for (int i = 0; i < 1 << 15; i++) G->bon[i] = 0; }
API(evalnow) int eval_now(void) { G->st[0].done[0] = G->st[0].done[1] = 0; return evaluate(0); }
// io[128]=候補の数, io[129..]=候補（最初の一手をこれに絞る）。戻り値は選んだ手。io[1]=深さ io[2]=点数 io[3]=読んだ局面数
// ---- 詰み探し（王手の連続だけを読む。証明数・反証数を使う df-pn） ----
#define MINF 100000000u
#define MCH 200
static inline int mfind(u64 k) { int i = (int)(k >> 7) & ((1 << 17) - 2); return G->mt[i].key == k ? i : G->mt[i + 1].key == k ? i + 1 : -1; }
static void mstore(u64 k, uint32_t pn, uint32_t dn, int mv, int len) {
  int i = mfind(k); if (i < 0) { i = (int)(k >> 7) & ((1 << 17) - 2); if ((G->mt[i].pn == 0 && G->mt[i].key) || (G->mt[i + 1].pn && min(G->mt[i + 1].pn, G->mt[i + 1].dn) < min(G->mt[i].pn, G->mt[i].dn))) i++; }
  G->mt[i].key = k; G->mt[i].pn = pn; G->mt[i].dn = dn; G->mt[i].mv = mv; G->mt[i].len = len;
}
static inline int lined(int a, int b) { int r = a / 9 - b / 9, c = a % 9 - b % 9; return !r || !c || r == c || r == -c || (iabs(c) == 1 && iabs(r) == 2); }
static void mate_(int ply, int or, uint32_t pt, uint32_t dt, uint32_t *rp, uint32_t *rd) {
  u16 l[600], mv[MCH]; u64 ck[MCH]; u8 bad[MCH]; int sd = G->side, c = in_check(sd), n = c ? gen_evasions(l, c) : gen(l, 3, 0), k = 0, ek = G->S81[G->king[sd ^ 1]]; u64 me = G->st[ply].key;
  if ((!(++G->mn & 127) && now() > G->mend) || (G->mlim && G->mn > G->mlim)) G->mstop = 1;
  for (int i = 0; i < n && k < MCH; i++) {
    int m = l[i], fr = m >> 7 & 127; if (or && !lined(m & 127, ek) && (fr > 80 || !lined(fr, ek))) continue;
    do_move(m, ply); if (!in_check(sd) && (!or || in_check(sd ^ 1)) && !(or && fr == 81 + FU && !has_evasion(ply + 1))) {
      mv[k] = m; ck[k] = G->st[ply + 1].key; bad[k] = 0; for (int j = ply - 3; j >= 0; j -= 2) if (G->st[j].key == ck[k]) bad[k] = 1; k++; }
    undo_move(ply);
  }
  if (!k) { *rp = or ? MINF : 0; *rd = or ? 0 : MINF; mstore(me, *rp, *rd, 0, 0); return; }
  if (ply > MAXPLY - 8 || (or && G->mdep && ply >= G->mdep)) { *rp = MINF; *rd = 0; return; } // mdep: この手数より長い詰みは探さない
  for (;;) {
    uint32_t sum = 0, b1 = MINF + 1, b2 = MINF + 1, bo = 0; int bi = 0, len = or ? 9999 : 0, bm = 0, all = 1;
    for (int i = 0; i < k; i++) {
      uint32_t p = 1, d = 1; int L = 0; if (bad[i]) p = MINF, d = 0; else { int h = mfind(ck[i]); if (h >= 0) p = G->mt[h].pn, d = G->mt[h].dn, L = G->mt[h].len; }
      uint32_t a = or ? p : d, o = or ? d : p; sum = sum + o > MINF ? MINF : sum + o; if (p == 0) { if (or ? L + 1 < len : L + 1 > len) len = L + 1, bm = mv[i]; }
      if (a < b1 || (a == b1 && o < bo)) b2 = b1, b1 = a, bi = i, bo = o; else if (a < b2) b2 = a;
    }
    uint32_t pn = or ? b1 : sum, dn = or ? sum : b1; if (or && pn == 0) dn = MINF; if (!or && dn == 0) pn = MINF; if (!or && pn == 0) dn = MINF;
    if (pn >= pt || dn >= dt || !pn || !dn || G->mstop) { mstore(me, pn, dn, pn ? mv[bi] : bm, pn ? 0 : len); *rp = pn; *rd = dn; return; }
    uint32_t x, y, lim = b2 + b2 / 4 + 1; if (or) x = pt < lim ? pt : lim, y = dt - dn + bo; else y = dt < lim ? dt : lim, x = pt - pn + bo;
    do_move(mv[bi], ply); uint32_t p, d; mate_(ply + 1, !or, x, y, &p, &d); undo_move(ply); if (p == MINF && d == 0 && (ply + 1 > MAXPLY - 8 || (!or && G->mdep && ply + 1 >= G->mdep))) bad[bi] = 1;
  }
}
// 詰みがあれば最初の一手を返す。io[4]=手数 io[5]=読んだ数
API(mate) int mate(double ms) {
  uint32_t p, d; G->mn = G->mstop = 0; G->mend = now() + ms; mate_(0, 1, MINF, MINF, &p, &d); G->io[4] = 0; G->io[5] = G->mn; if (p) return 0;
  int h = mfind(G->st[0].key); if (h < 0) return 0; G->io[4] = G->mt[h].len; return G->mt[h].mv;
}
static void mclear(void) { for (int i = 0; i < 1 << 17; i++) G->mt[i].key = 0; }
#ifndef SH
#define SH .35 // 短い詰みを探し直す時間の割合
#endif
// 手数 len の詰みが見つかっているとき、もっと短い詰みがないか探し直す。戻り値は最初の一手（io[4]=手数）
static int shorter(int mm, int len, double ms) {
  double end = now() + ms; for (double t; len > 3 && (t = end - now()) > 1;) { mclear(); G->mdep = len - 2; int m = mate(t); G->mdep = 0; if (!m || G->io[4] >= len) break; mm = m; len = G->io[4]; }
  mclear(); G->io[4] = len; return mm; // 手数を限って調べた「詰まない」は、ふだんの読みに使えないので消す
}
#ifndef VF
#define VF .05
#endif
#ifndef RE
#define RE .3
#endif
static int go_(double ms, int maxd);
// 選んだ手 m と、その先の読み筋の局面で、手番の側に詰みがないかを調べる。読みが気づいていない詰みが見つかれば 1
static int verify(int m, double ms) {
  int ply = 1, found = 0; do_move(m, 0);
  while (ply < 14) {
    u64 k = G->st[ply].key; TE *e = tt_probe(k);
    if (!in_check(G->side)) { int h = mfind(k); if (h < 0 || G->mt[h].pn) { uint32_t p, d; G->mn = G->mstop = 0; G->mend = now() + (ply == 1 ? ms : ms / 5); mate_(ply, 1, MINF, MINF, &p, &d); if (!p) { found = 1; break; } } }
    if (!e || !e->mv || !pseudo(e->mv)) break; int sd = G->side; do_move(e->mv, ply++); if (in_check(sd)) break;
  }
  while (ply) undo_move(--ply); return found;
}
// ---- 静かな決め手: 王手ではないが、相手がどう受けても詰む手（必至）を探す ----
#ifndef HQ
#define HQ .2 // 使う時間の割合
#endif
#ifndef HS
#define HS 700 // この点数以上に優勢なときだけ探す
#endif
#ifndef HN1
#define HN1 400
#endif
static u16 hkill[8]; static double hend; static int hlim, hsure; // hkill: 直前にうまく受けられた手。次の候補でも最初に試して早く見切る  hlim: 1か所で読む量  hsure: 受かると言い切れたか
static int mated(int ply, int lim) { // 手番側が連続王手で詰ませられるか
  int h = mfind(G->st[ply].key); hsure = 0; if (h >= 0) { if (!G->mt[h].pn) return 1; if (!G->mt[h].dn) { hsure = 1; return 0; } }
  uint32_t p, d; G->mn = G->mstop = 0; G->mlim = lim; G->mend = hend; mate_(ply, 1, MINF, MINF, &p, &d); G->mlim = 0; hsure = d == 0; return p == 0;
}
static int allmate(int ply, int dep) { // 相手の番。どう指しても、こちらが詰ませられるか
  u16 l[600]; int sd = G->side, c = in_check(sd), n = c ? gen_evasions(l, c) : gen(l, 3, 0);
  for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) {
    int m = l[i]; if ((m == hkill[ply]) == pass) continue; if (now() > hend) { hsure = 0; return 0; }
    do_move(m, ply); if (in_check(sd) || ((m >> 7) == 81 + FU && !has_evasion(ply + 1))) { undo_move(ply); continue; }
    int us = G->side, ck = in_check(us), ok = 0;
    if (!ck || dep <= 0) ok = mated(ply + 1, hlim);
    else { // 逆に王手をされたら、受けたうえで、まだ決まっているかを見る
      ok = mated(ply + 1, HN1); u16 e[600]; int k = ok ? 0 : gen_evasions(e, ck);
      for (int j = 0; j < k && !ok; j++) { do_move(e[j], ply + 1); if (!in_check(us) && !((e[j] >> 7) == 81 + FU && !has_evasion(ply + 2))) ok = allmate(ply + 2, dep - 1); undo_move(ply + 1); }
      hsure = 0;
    }
    undo_move(ply); if (!ok) { hkill[ply] = m; return 0; }
  }
  return 1;
}
static int quietwin(double ms, int first) { // 見つかればその手。first: 読みが選んだ手（先に調べる）
  int rn = G->io[128], n = 0; u16 c[600]; hend = now() + ms; for (int i = 0; i < 8; i++) hkill[i] = 0;
  for (int i = -1; i < rn && now() < hend; i++) { // まず「次に詰ますぞ」という手（詰めろ）だけを残す
    int m = i < 0 ? first : G->io[129 + i]; if (i >= 0 && m == first) continue;
    do_move(m, 0); int ok = 0; if (!in_check(G->side)) { do_null(1); ok = mated(2, HN1); G->side ^= 1; } undo_move(0); if (ok) c[n++] = m;
  }
  G->io[6] = n; for (hlim = 1500; hlim < 200000 && now() < hend; hlim *= 5) for (int i = 0; i < n && now() < hend; i++) { if (!c[i]) continue; do_move(c[i], 0); int ok = allmate(1, 2); undo_move(0); if (ok) return c[i]; if (hsure) c[i] = 0; }
  return 0;
}
static int waste(int m) { int sd = G->side; if (see(m) >= 0) return 0; do_move(m, 0); int c = in_check(G->side); undo_move(0); return c; } // 駒をただで捨てる王手
// io[121]=詰み探しに使う時間（％、0なら使わない）。自分の詰み → ふつうの読み → 選んだ手の先に見落とした詰みがないかの点検（あれば読み直す）
API(go) int go(double ms, int maxd) {
  int t = G->io[121], rn = G->io[128], nodes = 0; G->useMt = t > 0; if (!t) return go_(ms, maxd);
  double t0 = now(); int mm = mate(ms * t / 100), ml = G->io[4], ok = 0, m; nodes = G->mn; for (int i = 0; i < rn; i++) ok |= G->io[129 + i] == mm; if (!ok) mm = 0;
  if (mm && SH > 0) { int o = mm; mm = shorter(mm, ml, ms * SH); ml = G->io[4]; ok = 0; for (int i = 0; i < rn; i++) ok |= G->io[129 + i] == mm; if (!ok) mm = o; G->io[1] = ml; G->io[2] = MATE - ml; G->io[3] = nodes; return mm; }
  if (mm && ml <= 5) { G->io[1] = ml; G->io[2] = MATE - ml; G->io[3] = nodes; return mm; }
  ms -= now() - t0; m = go_(mm ? ms * .3 : ms, maxd); nodes += G->io[3];
  if (mm) { if (G->io[2] < MATE - ml) { m = mm; G->io[1] = ml; G->io[2] = MATE - ml; } G->io[3] = nodes; return m; }
  for (int i = 0; i < 8 && iabs(G->io[2]) < MATE - 500 && now() - t0 < ms * 1.6 && verify(m, ms * VF); i++) { m = go_(ms * RE, maxd); nodes += G->io[3]; }
  if (HQ > 0 && G->io[2] >= HS && G->io[2] < MATE - 500) { int q = quietwin(ms * HQ, m); if (q) { m = q; G->io[2] = MATE - 40; } }
  if (G->io[2] < -1500 && waste(m)) { // 負けかけているときに、駒を捨てるだけの王手で先のばししない
    int sc = G->io[2], dp = G->io[1], k = 0, w = 0, sv[600]; for (int i = 0; i < rn; i++) sv[i] = G->io[129 + i];
    for (int i = 0; i < rn; i++) if (waste(sv[i])) w++; else G->io[129 + k++] = sv[i];
    if (k) { G->io[128] = k; int q = go_(ms * .3, maxd); nodes += G->io[3]; if (sc < -MATE + 500 || G->io[2] > sc - 600) m = q; else G->io[2] = sc, G->io[1] = dp; }
    for (int i = 0; i < rn; i++) G->io[129 + i] = sv[i]; G->io[128] = rn;
  }
  G->io[3] = nodes; return m;
}
static int go_(double ms, int maxd) {
  G->rsc = 32000; G->rside = G->side; G->t0 = now(); G->hard = G->t0 + ms; G->stop = 0; G->nodes = 0; G->age = (G->age + 1) & 31; G->st[0].done[0] = G->st[0].done[1] = 0; G->st[0].ev = 32000;
  int rn = G->rootn = G->io[128]; for (int i = 0; i < rn; i++) G->rootm[i] = G->io[129 + i]; for (int i = 0; i < MAXPLY + 8; i++) G->killer[i][0] = G->killer[i][1] = 0;
  int best = G->rootm[0], score = 0, done = 0, stable = 0; TE *e = tt_probe(G->st[0].key); if (e) for (int i = 0; i < rn; i++) if (G->rootm[i] == e->mv) best = e->mv;
  for (int d = 1; d <= maxd && d < 60; d++) {
    int w = 40, al = d > 4 ? max(score - w, -MATE) : -MATE, be = d > 4 ? min(score + w, MATE) : MATE, v; G->rootDepth = d;
    for (;;) {
      int j = 0; while (G->rootm[j] != best) j++; for (; j; j--) G->rootm[j] = G->rootm[j - 1]; G->rootm[0] = best;
      G->pv = 0; v = search(al, be, d, 0, 0, 0); if (G->stop) { if (G->pv) best = G->pv; break; }
      if (v <= al && al > -MATE) { if (d > 6 && v < score - 60) G->hard = max(0, 0) + G->t0 + ms * 1.4; al = max(v - w, -MATE); w *= 3; }
      else if (v >= be && be < MATE) { if (G->pv) best = G->pv; be = min(v + w, MATE); w *= 3; } else break;
      if (w > 1500) al = -MATE, be = MATE;
    }
    if (G->stop) break; if (G->pv && G->pv != best) { best = G->pv; stable = 0; } else stable++;
    score = v; done = d; if (d > 3 && iabs(v) < MATE - 500) G->rsc = v; double el = now() - G->t0; if (iabs(v) > MATE - 500 || el > ms * (stable > 5 ? .45 : .65) || rn == 1) break;
  }
  if (iabs(score) < MATE - 500) score -= G->bon[best]; G->io[1] = done; G->io[2] = score; G->io[3] = G->nodes; return best;
}
static int perft_(int d, int ply) { u16 l[600]; int c = in_check(G->side), n = c ? gen_evasions(l, c) : gen(l, 3, 0), t = 0, sd = G->side; for (int i = 0; i < n; i++) { if (!pseudo(l[i])) return -1000000000; do_move(l[i], ply); if (!in_check(sd) && !((l[i] >> 7) == 81 + FU && !has_evasion(ply + 1))) t += d > 1 ? perft_(d - 1, ply + 1) : 1; undo_move(ply); } return t; }
API(perft) int perft(int d) { return perft_(d, 0); }
// 差分で計算した点数が、最初から計算した点数と一致するか
API(selfcheck) int selfcheck(int n) { int bad = 0; rs = 777; for (int g = 0; g < n; g++) { int ply = 0; while (ply < 90) { u16 l[600]; int c = in_check(G->side), k = c ? gen_evasions(l, c) : gen(l, 3, 0), sd = G->side, ok = 0; for (int t = 0; t < 40 && k; t++) { int m = l[rnd() % k]; do_move(m, ply); if (in_check(sd)) { undo_move(ply); continue; } ok = 1; break; } if (!ok) break; ply++;
      if (rnd() % 3) continue; int a = evaluate(ply); u64 key = G->st[ply].key; St *s = G->st + ply; i16 sv[2][NH]; for (int p = 0; p < 2; p++) for (int j = 0; j < NH; j++) sv[p][j] = s->acc[p][j]; refresh(s, 0); refresh(s, 1); for (int p = 0; p < 2; p++) for (int j = 0; j < NH; j++) if (sv[p][j] != s->acc[p][j]) { bad++; break; } if (evaluate(ply) != a) bad++; (void)key; }
    while (ply) undo_move(--ply); } return bad; }
API(memsize) int memsize(void) { return sizeof(Big) + 0x180000; }
