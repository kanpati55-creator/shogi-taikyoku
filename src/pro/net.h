// 局面の良し悪しを判断する小さなニューラルネットの形（学習と対局で共通）
// マス: 0〜80（JSと同じ。左上＝9一）。すべて「自分側から見た」向きで数える
#ifndef NET_H
#define NET_H
#define NP 1696   // 駒の特徴 1458（盤上）+76（持ち駒）+162（両玉の位置）
#define NB 13     // 自玉の位置の区分
#define NH 128    // 片側の中間層
#define NL1 16
#define NL2 32
#define F_HAND 1458
#define F_KOWN 1534
#define F_KOPP 1615
// 将棋は左右を鏡に映しても良し悪しが同じ。自玉がいつも盤の左半分に来るように、必要なら左右を裏返して数える
static inline int mir(int s) { return s / 9 * 9 + 8 - s % 9; }
// 自玉の区分（裏返した後の升で）: 1段目・2段目は筋ごと、3段目は2つ、それより上は1つ
static inline int king_bucket(int s) { int r = s / 9, c = s % 9; return r == 8 ? c : r == 7 ? 5 + c : r == 6 ? 10 + (c > 2) : 12; }
// 駒の種類 1歩2香3桂4銀5金6角7飛 9と10杏11圭12全14馬15龍 → 0〜8（と金などは金と同じ扱い）
static const signed char PT9[16] = {-1, 0, 1, 2, 3, 4, 5, 6, -1, 4, 4, 4, 4, -1, 7, 8};
static const signed char HBASE[8] = {0, 0, 18, 22, 26, 30, 34, 36};
#define FB(enemy, t, s) (((enemy) * 9 + PT9[t]) * 81 + (s))
#define FHAND(enemy, t, n) (F_HAND + (enemy) * 38 + HBASE[t] + (n) - 1)
#endif
