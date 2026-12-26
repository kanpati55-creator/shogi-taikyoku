// 学習: clang -Ofast -mcpu=native -o train train.c && ./train 出力.bin 周回数 データ1 データ2 ...
// データは PackedSfenValue 形式（1局面40バイト）
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include <dispatch/dispatch.h>
#include <time.h>
#include "net.h"
typedef struct { uint16_t f[38]; uint8_t ks, ko; int16_t score; int8_t res; uint8_t ply; } Rec; // 82バイト
static uint16_t FL[1534], MR[1534]; // FL: 相手側から見た番号 MR: 左右を裏返した番号
static float WD = 0;
// 1局面を片側から見たときの特徴40個
static inline int feats(const Rec *r, int p, int *o);
static inline int sqc(int y) { return (y % 9) * 9 + 8 - y / 9; }
// 1局面を読む。使わない局面なら0、壊れていれば-1
static int decode(const uint8_t *p, Rec *o, int8_t *bd, int hd[2][8], int *stm) {
  int i = 0; 
#define B1() (v = p[i >> 3] >> (i & 7) & 1, i++, v)
  int v, side = B1(), k[2]; for (int j = 0; j < 2; j++) { k[j] = 0; for (int b = 0; b < 7; b++) k[j] |= B1() << b; }
  if (k[0] > 80 || k[1] > 80) return -1;
  memset(hd, 0, sizeof(int) * 16); memset(bd, 0, 81);
  bd[sqc(k[0])] = 8; bd[sqc(k[1])] = -8;
  int n = 0;
  for (int y = 0; y < 81; y++) {
    if (y == k[0] || y == k[1]) continue;
    if (!B1()) continue;
    int t; // 01 歩 / 0011 香 / 1011 桂 / 0111 銀 / 01111 金 / 011111 角 / 111111 飛（下位ビットから）
    if (!B1()) t = 1; else if (!B1()) t = B1() ? 3 : 2; else if (!B1()) t = 4; else if (!B1()) t = 5; else t = B1() ? 7 : 6;
    int pr = t == 5 ? 0 : B1(), c = B1(); if (pr) t += 8;
    bd[sqc(y)] = c ? -t : t; n++; if (i > 256) return -1;
  }
  while (i < 256) {
    int t; if (!B1()) t = 1; else if (!B1()) t = B1() ? 3 : 2; else if (!B1()) t = 4; else if (!B1()) t = 5; else t = B1() ? 7 : 6;
    if (t != 5 && B1()) return -1; int c = B1(); hd[c][t]++; n++;
  }
  if (i != 256 || n != 38) return -1;
  *stm = side;
  int m = 0;
  for (int s = 0; s < 81; s++) { int q = bd[s]; if (!q || q == 8 || q == -8) continue; int c = q < 0, t = c ? -q : q; o->f[m++] = FB(c ^ side, t, side ? 80 - s : s); }
  for (int c = 0; c < 2; c++) for (int t = 1; t < 8; t++) for (int j = 1; j <= hd[c][t]; j++) o->f[m++] = FHAND(c ^ side, t, j);
  int a = sqc(k[side]), b = sqc(k[!side]); o->ks = side ? 80 - a : a; o->ko = side ? 80 - b : b;
  o->score = *(int16_t *)(p + 32); int mv = *(uint16_t *)(p + 34), ply = *(uint16_t *)(p + 36); o->res = (int8_t)p[38]; o->ply = ply > 255 ? 255 : ply;
  if (abs(o->score) > 3500) return 0;
  if (!(mv >> 14 & 1) && ((mv >> 15) || bd[sqc(mv & 127)])) return 0; // 駒を取る・成る手が最善の局面は静かでないので除く
  return 1;
}
static inline int feats(const Rec *r, int p, int *o) {
  int ko = p ? 80 - r->ko : r->ks, ke = p ? 80 - r->ks : r->ko, m = ko % 9 > 4; if (m) ko = mir(ko), ke = mir(ke);
  for (int i = 0; i < 38; i++) { int f = p ? FL[r->f[i]] : r->f[i]; o[i] = m ? MR[f] : f; } o[38] = F_KOWN + ko; o[39] = F_KOPP + ke; return king_bucket(ko);
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

#define ROWS ((NB + 1) * NP)
#define BS 16384
#define NT 10
typedef float V[NH];
static V *W, *Wm, *Wv, *Wg; static uint32_t *stamp;
static float bF[NH], w1[NL1][2 * NH], b1[NL1], w2[NL2][2 * NL1], b2[NL2], w3[NL2], b3;
typedef struct { float bF[NH], w1[NL1][2 * NH], b1[NL1], w2[NL2][2 * NL1], b2[NL2], w3[NL2], b3; } Dense;
#define ND (sizeof(Dense) / 4)
static Dense P, Mo, Ve, Gt[NT];
static float *dacc; // [BS][2][NH]
static float SCALE = 600, LAMBDA = 0.8;
static inline float clip01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static uint32_t rs = 12345; static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static float urnd(void) { return rnd() / 4294967296.0f * 2 - 1; }

static inline void accs(const Rec *r, float a[2][NH]) {
  for (int p = 0; p < 2; p++) {
    int ff[40]; V *A = W + feats(r, p, ff) * NP, *S = W + NB * NP; float *x = a[p];
    memcpy(x, P.bF, sizeof(V));
    for (int i = 0; i < 40; i++) { int f = ff[i]; float *u = A[f], *v = S[f]; for (int j = 0; j < NH; j++) x[j] += u[j] + v[j]; }
  }
}
// 順方向（必要なら逆方向も）。戻り値は損失
static float step1(const Rec *r, Dense *g, float (*da)[NH], float *out) {
  float a[2][NH], h[2 * NH], z1[NL1], q[2 * NL1], z2[NL2], y2[NL2];
  accs(r, a); for (int p = 0; p < 2; p++) for (int j = 0; j < NH; j++) h[p * NH + j] = clip01(a[p][j]);
  for (int i = 0; i < NL1; i++) { float s = P.b1[i]; for (int j = 0; j < 2 * NH; j++) s += P.w1[i][j] * h[j]; z1[i] = s; q[i] = clip01(s); q[NL1 + i] = clip01(s * s); }
  float o = P.b3;
  for (int i = 0; i < NL2; i++) { float s = P.b2[i]; for (int j = 0; j < 2 * NL1; j++) s += P.w2[i][j] * q[j]; z2[i] = s; y2[i] = clip01(s); o += P.w3[i] * y2[i]; }
  if (out) *out = o;
  float pr = 1 / (1 + expf(-o)), t = LAMBDA / (1 + expf(-r->score / SCALE)) + (1 - LAMBDA) * (r->res + 1) * .5f, e = pr - t;
  if (g) {
    float d = 2 * e * pr * (1 - pr) * 4; // 二乗誤差
    float dq[2 * NL1] = {0}, dh[2 * NH] = {0};
    g->b3 += d;
    for (int i = 0; i < NL2; i++) { g->w3[i] += d * y2[i]; if (z2[i] <= 0 || z2[i] >= 1) continue; float k = d * P.w3[i]; g->b2[i] += k; for (int j = 0; j < 2 * NL1; j++) { g->w2[i][j] += k * q[j]; dq[j] += k * P.w2[i][j]; } }
    for (int i = 0; i < NL1; i++) { float k = 0, s = z1[i]; if (s > 0 && s < 1) k += dq[i]; if (s * s < 1) k += dq[NL1 + i] * 2 * s; if (k == 0) continue; g->b1[i] += k; for (int j = 0; j < 2 * NH; j++) { g->w1[i][j] += k * h[j]; dh[j] += k * P.w1[i][j]; } }
    for (int p = 0; p < 2; p++) for (int j = 0; j < NH; j++) { float x = a[p][j], k = x > 0 && x < 1 ? dh[p * NH + j] : 0; da[p][j] = k; g->bF[j] += k; }
  }
  return e * e;
}
static inline void adam(float *w, float *m, float *v, const float *g, int n, float lr, float sc, float lim) {
  for (int i = 0; i < n; i++) { float x = g[i] * sc; m[i] = .9f * m[i] + .1f * x; v[i] = .999f * v[i] + .001f * x * x; float u = w[i] * (1 - lr * WD) - lr * m[i] / (sqrtf(v[i]) + 1e-7f); w[i] = u > lim ? lim : u < -lim ? -lim : u; }
}
static void save(const char *fn) {
  FILE *f = fopen(fn, "wb"); long cl = 0; int8_t row[NH]; 
  for (int b = 0; b < NB; b++) for (int i = 0; i < NP; i++) { for (int j = 0; j < NH; j++) { float x = (W[b * NP + i][j] + W[NB * NP + i][j]) * 127; if (x > 127) x = 127, cl++; if (x < -127) x = -127, cl++; row[j] = lrintf(x); } fwrite(row, 1, NH, f); }
  int16_t s; for (int j = 0; j < NH; j++) { s = lrintf(P.bF[j] * 127); fwrite(&s, 2, 1, f); }
  for (int i = 0; i < NL1; i++) for (int j = 0; j < 2 * NH; j++) { float x = P.w1[i][j] * 1024; s = lrintf(x); fwrite(&s, 2, 1, f); }
  fwrite(P.b1, 4, NL1 + NL2 * 2 * NL1 + NL2 + NL2 + 1, f); fclose(f);
  printf("  保存 %s（丸めで切れた重み %.4f%%）\n", fn, 100.0 * cl / ((double)NB * NP * NH));
}
int main(int argc, char **argv) {
  int nf = argc - 3; float epochs = atof(argv[2]); if (getenv("LAMBDA")) LAMBDA = atof(getenv("LAMBDA"));
  for (int i = 0; i < 1458; i++) FL[i] = (i / 81 + 9) % 18 * 81 + 80 - i % 81; for (int i = 0; i < 76; i++) FL[1458 + i] = 1458 + (i + 38) % 76;
  for (int i = 0; i < 1534; i++) MR[i] = i < 1458 ? i / 81 * 81 + mir(i % 81) : i; if (getenv("WD")) WD = atof(getenv("WD"));
  double t0 = now(); long total = 0; uint8_t **raw = malloc(8 * nf); long *cnt = malloc(8 * nf);
  for (int i = 0; i < nf; i++) { FILE *f = fopen(argv[3 + i], "rb"); fseek(f, 0, SEEK_END); cnt[i] = ftell(f) / 40; fclose(f); total += cnt[i]; }
  Rec *R = malloc((total + 64) * sizeof(Rec)); long CH = 64; __block long bad = 0; long n = 0, nv = 0; Rec *Vd = malloc(400000 * sizeof(Rec));
  for (int i = 0; i < nf; i++) { // 1ファイルずつ読んで、使う局面だけを詰めて残す（全部を一度に載せるとメモリが足りない）
    { FILE *f = fopen(argv[3 + i], "rb"); raw[i] = malloc(cnt[i] * 40); cnt[i] = fread(raw[i], 40, cnt[i], f); fclose(f); }
    long c = cnt[i], per = (c + CH - 1) / CH; long *got = calloc(CH, 8); Rec *base = R + n; uint8_t *src = raw[i];
    dispatch_apply(CH, DISPATCH_APPLY_AUTO, ^(size_t k) { int8_t bd[81]; int hd[2][8], sd; long b = 0; for (long j = k * per; j < (long)(k + 1) * per && j < c; j++) { int r = decode(src + j * 40, base + k * per + got[k], bd, hd, &sd); if (r > 0) got[k]++; else if (r < 0) b++; } __sync_fetch_and_add(&bad, b); });
    long w = 0; for (int k = 0; k < CH; k++) { memmove(base + w, base + k * per, got[k] * sizeof(Rec)); w += got[k]; }
    if (i == nf - 1) { nv = 300000; w -= nv; memcpy(Vd, base + w, nv * sizeof(Rec)); w -= 2000; }
    n += w; free(raw[i]); free(got);
  }
  printf("読込 %ld局面 使用 %ld 検証 %ld 壊れ %ld (%.0f秒)\n", total, n, nv, bad, now() - t0); fflush(stdout);
  W = calloc(ROWS, sizeof(V)); Wm = calloc(ROWS, sizeof(V)); Wv = calloc(ROWS, sizeof(V)); Wg = calloc(ROWS, sizeof(V)); stamp = calloc(ROWS, 4);
  for (int i = 0; i < NP; i++) for (int j = 0; j < NH; j++) W[NB * NP + i][j] = urnd() * .08f;
  for (int j = 0; j < NH; j++) P.bF[j] = .4f;
  for (int i = 0; i < NL1; i++) for (int j = 0; j < 2 * NH; j++) P.w1[i][j] = urnd() * .1f;
  for (int i = 0; i < NL2; i++) { for (int j = 0; j < 2 * NL1; j++) P.w2[i][j] = urnd() * .3f; P.b2[i] = .2f; P.w3[i] = urnd() * .3f; }
  dacc = malloc(sizeof(float) * BS * 2 * NH); uint32_t *idx = malloc(4 * BS);
  long steps = n * epochs / BS; double run = 0; float LR = getenv("LR") ? atof(getenv("LR")) : 1e-3f; t0 = now();
  uint64_t x64 = 88172645463325252ULL;
  for (long st = 1; st <= steps; st++) {
    for (int i = 0; i < BS; i++) { x64 ^= x64 << 13; x64 ^= x64 >> 7; x64 ^= x64 << 17; idx[i] = x64 % n; }
    float pg = (float)st / steps, lr = LR * (st < 200 ? st / 200.f : 1) * (.5f * (1 + cosf(M_PI * pg)) * .98f + .02f);
    memset(Gt, 0, sizeof Gt); double *ls = calloc(NT, 8); static uint32_t ST; ST = st;
    dispatch_apply(NT * 4, DISPATCH_APPLY_AUTO, ^(size_t k) { static __thread Dense *tg; if (!tg) tg = malloc(sizeof(Dense)); memset(tg, 0, sizeof(Dense)); double l = 0; int per = BS / (NT * 4) + 1;
      for (int i = k * per; i < (int)(k + 1) * per && i < BS; i++) { __builtin_prefetch(R + idx[i + 8 < BS ? i + 8 : i]); l += step1(R + idx[i], tg, (float(*)[NH])(dacc + (long)i * 2 * NH), 0); }
      static int lock; while (__sync_lock_test_and_set(&lock, 1)); float *a = (float *)&Gt[0], *b = (float *)tg; for (int i = 0; i < (int)ND; i++) a[i] += b[i]; ls[0] += l; __sync_lock_release(&lock); });
    float sc = 1.f / BS; 
    dispatch_apply(NT * 2, DISPATCH_APPLY_AUTO, ^(size_t k) { static __thread int *tl; if (!tl) tl = malloc(4 * ROWS); int nt = 0;
      for (int i = 0; i < BS; i++) { const Rec *r = R + idx[i]; for (int p = 0; p < 2; p++) { int ff[40], bk = feats(r, p, ff) * NP; const float *d = dacc + ((long)i * 2 + p) * NH;
        for (int q = 0; q < 40; q++) { int f = ff[q]; if (f % (NT * 2) != (int)k) continue;
          for (int z = 0; z < 2; z++) { int row = (z ? NB * NP : bk) + f; float *g = Wg[row]; if (stamp[row] != ST) { stamp[row] = ST; tl[nt++] = row; memcpy(g, d, sizeof(V)); } else for (int j = 0; j < NH; j++) g[j] += d[j]; } } } }
      for (int i = 0; i < nt; i++) { int row = tl[i]; adam(W[row], Wm[row], Wv[row], Wg[row], NH, lr, sc, .99f); } });
    adam((float *)&P, (float *)&Mo, (float *)&Ve, (float *)&Gt[0], ND, lr, sc, 16.f);
    run = run ? run * .99 + ls[0] / BS * .01 : ls[0] / BS; free(ls);
    if (st % (steps / 10 ? steps / 10 : 1) == 0 || st == 50) {
      double *vl = calloc(NT * 4, 8), *vr = calloc(NT * 4, 8); long per = nv / (NT * 4); dispatch_apply(NT * 4, DISPATCH_APPLY_AUTO, ^(size_t k) { for (long i = k * per; i < (long)(k + 1) * per; i++) { float o; step1(Vd + i, 0, 0, &o); float pr = 1 / (1 + expf(-o)), a = pr - 1 / (1 + expf(-Vd[i].score / SCALE)), b = pr - (Vd[i].res + 1) * .5f; vl[k] += a * a; vr[k] += b * b; } });
      double s = 0, s2 = 0; for (int k = 0; k < NT * 4; k++) s += vl[k], s2 += vr[k]; free(vl); free(vr);
      printf("%5ld/%ld 学習 %.5f 検証[点数 %.5f 勝敗 %.5f] (%.0f秒)\n", st, steps, run, s / (per * NT * 4), s2 / (per * NT * 4), now() - t0); fflush(stdout);
    }
  }
  save(argv[1]);
}
