// Independent reference for heads-up push/fold: all-in equities by sampling, then plain CFR on the 169x169 game.
// Also checks the 7-card evaluator against a slow, simple 5-card evaluator.
// usage: pushfold_ref <stack bb> <samples in millions> [ante each]   -> prints "class jam call" per line
#include "../src/engine.h"
static int slow5(const int* c) { // straightforward: category then ordered ranks
    int r[5], s[5]; for (int i = 0; i < 5; i++) { r[i] = c[i] >> 2; s[i] = c[i] & 3; } sort(r, r + 5, greater<int>());
    bool flush = s[0] == s[1] && s[1] == s[2] && s[2] == s[3] && s[3] == s[4];
    bool straight = false; int top = r[0]; if (r[0] - r[4] == 4 && r[0] != r[1] && r[1] != r[2] && r[2] != r[3] && r[3] != r[4]) straight = true;
    if (r[0] == 12 && r[1] == 3 && r[2] == 2 && r[3] == 1 && r[4] == 0) { straight = true; top = 3; }
    int cnt[13] = {0}; for (int i = 0; i < 5; i++) cnt[r[i]]++;
    vector<pair<int, int>> g; for (int k = 12; k >= 0; k--) if (cnt[k]) g.push_back({cnt[k], k}); sort(g.begin(), g.end(), greater<pair<int, int>>());
    int cat; if (straight && flush) cat = 8; else if (g[0].first == 4) cat = 7; else if (g[0].first == 3 && g[1].first == 2) cat = 6; else if (flush) cat = 5; else if (straight) cat = 4; else if (g[0].first == 3) cat = 3; else if (g[0].first == 2 && g[1].first == 2) cat = 2; else if (g[0].first == 2) cat = 1; else cat = 0;
    int v = cat; if (straight) { v = v * 13 + top; for (int i = 0; i < 4; i++) v *= 13; return v; } for (int i = 0; i < 5; i++) v = v * 13 + (i < (int)g.size() ? g[i].second : 0); return v;
}
static int slow7(const int* c) { int best = -1; for (int a = 0; a < 7; a++) for (int b = a + 1; b < 7; b++) { int h[5], k = 0; for (int i = 0; i < 7; i++) if (i != a && i != b) h[k++] = c[i]; best = max(best, slow5(h)); } return best; }
int main(int argc, char** argv) {
    initCards(); double S = argc > 1 ? atof(argv[1]) : 10; long M = (argc > 2 ? atol(argv[2]) : 50) * 1000000L; double ante = argc > 3 ? atof(argv[3]) : 0;
    Rng r; r.seed(4242);
    { int bad = 0; for (int it = 0; it < 300000; it++) { int d[52]; for (int i = 0; i < 52; i++) d[i] = i; for (int i = 0; i < 14; i++) swap(d[i], d[i + r.below(52 - i)]);
        u32 a = evalCards(d, 7), b = evalCards(d + 7, 7); int sa = slow7(d), sb = slow7(d + 7); if ((a > b) != (sa > sb) || (a == b) != (sa == sb)) bad++; }
      fprintf(stderr, "evaluator check: 300000 pairs of 7-card hands, %d disagreements with the slow evaluator\n", bad); if (bad) return 1; }
    static double win[NC][NC], cnt[NC][NC];
    for (long it = 0; it < M; it++) { int d[9]; for (int i = 0; i < 9; i++) { again: d[i] = r.below(52); for (int j = 0; j < i; j++) if (d[j] == d[i]) goto again; }
        int h1[7] = {d[4], d[5], d[6], d[7], d[8], d[0], d[1]}, h2[7] = {d[4], d[5], d[6], d[7], d[8], d[2], d[3]}; u32 a = evalCards(h1, 7), b = evalCards(h2, 7);
        int ca = HCLS[HIDX[d[0]][d[1]]], cb = HCLS[HIDX[d[2]][d[3]]]; double w = a > b ? 1 : a == b ? 0.5 : 0; win[ca][cb] += w; cnt[ca][cb]++; win[cb][ca] += 1 - w; cnt[cb][ca]++; }
    // exact number of card-compatible combo pairs per class pair
    static double pairs[NC][NC]; for (int a = 0; a < NH; a++) for (int b = 0; b < NH; b++) if (H1[a] != H1[b] && H1[a] != H2[b] && H2[a] != H1[b] && H2[a] != H2[b]) pairs[HCLS[a]][HCLS[b]]++;
    static double eq[NC][NC]; for (int a = 0; a < NC; a++) for (int b = 0; b < NC; b++) eq[a][b] = cnt[a][b] > 0 ? win[a][b] / cnt[a][b] : 0.5;
    // SB: fold (-0.5-ante) or jam. BB: fold (-1-ante) or call. Pot when called 2S (stacks S include the blinds; antes are extra dead money).
    vector<double> rj(NC, 0), rf(NC, 0), rc(NC, 0), rbf(NC, 0), sj(NC, 0), sc(NC, 0);
    for (int it = 1; it <= 20000; it++) {
        vector<double> pj(NC), pc(NC); for (int c = 0; c < NC; c++) { double a = max(rj[c], 0.0), b = max(rf[c], 0.0); pj[c] = a + b > 0 ? a / (a + b) : 0.5; a = max(rc[c], 0.0); b = max(rbf[c], 0.0); pc[c] = a + b > 0 ? a / (a + b) : 0.5; }
        for (int a = 0; a < NC; a++) { double uj = 0, tot = 0; for (int b = 0; b < NC; b++) { double w = pairs[a][b]; tot += w; uj += w * (pc[b] * ((2 * eq[a][b] - 1) * S + 2 * ante * eq[a][b] - ante) + (1 - pc[b]) * (1 + ante)); } uj /= tot; double uf = -0.5 - ante; double u = pj[a] * uj + (1 - pj[a]) * uf; rj[a] += it * (uj - u); rf[a] += it * (uf - u); sj[a] += it * pj[a]; }
        for (int b = 0; b < NC; b++) { double ucall = 0, ufold = 0; for (int a = 0; a < NC; a++) { double w = pairs[a][b] * pj[a]; ucall += w * ((2 * eq[b][a] - 1) * S + 2 * ante * eq[b][a] - ante); ufold += w * (-1 - ante); } double u = pc[b] * ucall + (1 - pc[b]) * ufold; rc[b] += it * (ucall - u); rbf[b] += it * (ufold - u); sc[b] += it * pc[b]; }
    }
    double W = 20000.0 * 20001 / 2, tj = 0, tc = 0; for (int c = 0; c < NC; c++) { tj += CLS_COMBOS[c] * sj[c] / W; tc += CLS_COMBOS[c] * sc[c] / W; printf("%s %.4f %.4f\n", className(c).c_str(), sj[c] / W, sc[c] / W); }
    fprintf(stderr, "reference: stack %.1f bb, ante %.2f: jam %.1f%%, call %.1f%%\n", S, ante, 100 * tj / 1326, 100 * tc / 1326); return 0;
}
