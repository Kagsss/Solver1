// Second, separately written solver for push/fold games with any number of players, stacks and antes.
// It shares only the tree builder and the card evaluator with the engine. The solving method is different
// (chance-sampled CFR that updates every player on every deal) and the payouts are computed chip by chip.
// usage: cs_ref cfg.json <millions of deals>   -> prints one JSON line per decision like "pre dump"
#include "../src/engine.h"
static string readFile(const string& p) { FILE* f = fopen(p.c_str(), "rb"); if (!f) return ""; string s; char b[65536]; size_t k; while ((k = fread(b, 1, sizeof b, f)) > 0) s.append(b, k); fclose(f); return s; }
static Game g; static int N; static vector<vector<double>> R, A;   // per decision node: [class*nA + a]
static const int UNIT = 20;   // chips are counted in 1/20 of a big blind
// chip-by-chip payout: every chip level goes to the best hand among the seats that put that chip in
static void payout(const PState& s, const u32* rank, double* util) {
    int c[MAXN]; u32 alive = ((1u << N) - 1) & ~s.folded; int mx = 0; for (int p = 0; p < N; p++) { c[p] = (int)lround(s.bet[p] * UNIT); mx = max(mx, c[p]); util[p] = -(s.bet[p] + s.ante[p]); }
    auto award = [&](double chips, int level) { u32 best = 0; int cnt = 0; for (int p = 0; p < N; p++) if ((alive >> p & 1) && c[p] >= level) { if (!cnt || rank[p] > best) { best = rank[p]; cnt = 1; } else if (rank[p] == best) cnt++; }
        for (int p = 0; p < N; p++) if ((alive >> p & 1) && c[p] >= level && rank[p] == best) util[p] += chips / cnt; };
    int low = 1 << 30; for (int p = 0; p < N; p++) if (alive >> p & 1) low = min(low, c[p]);
    award(s.dead, low);
    if (g.cfg.hasBonus) { u32 best = 0; int cnt = 0; for (int p = 0; p < N; p++) if (alive >> p & 1) { if (!cnt || rank[p] > best) { best = rank[p]; cnt = 1; } else if (rank[p] == best) cnt++; }
        for (int w = 0; w < N; w++) if ((alive >> w & 1) && rank[w] == best) if (cnt == 1 || g.cfg.bonusSplit) for (int p = 0; p < N; p++) util[p] += g.cfg.bonus[w][p] / cnt; }
    for (int lvl = 1; lvl <= mx; lvl++) { int n = 0; for (int p = 0; p < N; p++) if (c[p] >= lvl) n++; award((double)n / UNIT, lvl); }
}
static void walk(int id, const int* cls, const u32* rank, const double* reach, double* util, double w) {
    PreNode& n = g.nodes[id];
    if (n.type != T_DECIDE) { if (n.type == T_FLOP) { fprintf(stderr, "this reference only handles push/fold trees\n"); exit(2); } payout(n.st, rank, util); return; }
    int p = n.player, nA = n.nA, c = cls[p]; double* r = &R[n.di][c * nA]; double sg[MAXA], sum = 0; for (int a = 0; a < nA; a++) { sg[a] = max(r[a], 0.0); sum += sg[a]; } for (int a = 0; a < nA; a++) sg[a] = sum > 0 ? sg[a] / sum : 1.0 / nA;
    double ua[MAXA][MAXN]; for (int q = 0; q < N; q++) util[q] = 0;
    for (int a = 0; a < nA; a++) { double nr[MAXN]; for (int q = 0; q < N; q++) nr[q] = reach[q]; nr[p] *= sg[a]; walk(n.child[a], cls, rank, nr, ua[a], w); for (int q = 0; q < N; q++) util[q] += sg[a] * ua[a][q]; }
    double others = 1; for (int q = 0; q < N; q++) if (q != p) others *= reach[q];
    for (int a = 0; a < nA; a++) { r[a] += w * others * (ua[a][p] - util[p]); A[n.di][c * nA + a] += w * reach[p] * sg[a]; }
}
int main(int argc, char** argv) {
    initCards(); g.cfg = configFromJson(parseJson(readFile(argv[1]))); g.cfg.rakePct = 0; g.buildTree(); N = g.N; long M = (argc > 2 ? atol(argv[2]) : 2) * 1000000L;
    R.resize(g.nDecide); A.resize(g.nDecide); for (auto& n : g.nodes) if (n.type == T_DECIDE) { R[n.di].assign(NC * n.nA, 0); A[n.di].assign(NC * n.nA, 0); }
    Rng rng; rng.seed(777);
    for (long it = 1; it <= M; it++) { int deck[52]; for (int i = 0; i < 52; i++) deck[i] = i; for (int i = 0; i < 5 + 2 * N; i++) swap(deck[i], deck[i + rng.below(52 - i)]);
        int cls[MAXN]; u32 rank[MAXN]; for (int p = 0; p < N; p++) { int h[7] = {deck[0], deck[1], deck[2], deck[3], deck[4], deck[5 + 2 * p], deck[6 + 2 * p]}; rank[p] = evalCards(h, 7); cls[p] = HCLS[HIDX[h[5]][h[6]]]; }
        double reach[MAXN], util[MAXN]; for (int p = 0; p < N; p++) reach[p] = 1; walk(0, cls, rank, reach, util, (double)it); }
    static const char* L = "FXCRA";
    for (int id = 0; id < (int)g.nodes.size(); id++) { PreNode& n = g.nodes[id]; if (n.type != T_DECIDE) continue; string path; { vector<char> v; for (int x = id; g.nodes[x].parent >= 0; x = g.nodes[x].parent) v.push_back(L[g.nodes[g.nodes[x].parent].atype[g.nodes[x].pact]]); path.assign(v.rbegin(), v.rend()); }
        printf("{\"path\":\"%s\",\"seat\":%d,\"acts\":[", path.c_str(), n.player); for (int a = 0; a < n.nA; a++) printf("%s[%d,%.3f]", a ? "," : "", n.atype[a], n.ato[a]); printf("],\"strat\":[");
        for (int c = 0; c < NC; c++) { double s = 0; for (int a = 0; a < n.nA; a++) s += A[n.di][c * n.nA + a]; for (int a = 0; a < n.nA; a++) printf("%s%.4f", c + a ? "," : "", s > 0 ? A[n.di][c * n.nA + a] / s : 1.0 / n.nA); } printf("]}\n"); }
    return 0;
}
