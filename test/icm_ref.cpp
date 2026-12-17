// Separately written reference for push/fold games with tournament prizes (ICM).
// It shares only the tree builder and the card evaluator with the engine. The solving method is different
// (chance-sampled CFR that updates every player on every deal), the pot is paid out chip by chip, and the
// prize shares are worked out by listing every finishing order one place at a time.
// usage: icm_ref cfg.json <millions of deals>   -> prints one JSON line per decision like "pre dump"
//        icm_ref numbers                        -> prints prize shares for a few fixed stack sets (for a hand check)
#include "../src/engine.h"
static string readFile(const string& p) { FILE* f = fopen(p.c_str(), "rb"); if (!f) return ""; string s; char b[65536]; size_t k; while ((k = fread(b, 1, sizeof b, f)) > 0) s.append(b, k); fclose(f); return s; }
static Game g; static int N; static vector<vector<double>> R, A;
static const int UNIT = 20;   // chips are counted in 1/20 of a big blind
static vector<double> PRIZE;
// knockout bounties, read from the setup file by this program itself: money on each head, the part of a head paid in
// cash, and all bounty money still to be won
static vector<double> HEAD; static double CASHPART = 1, BPOOL = 0;

// every finishing order: pick who takes the next place, in proportion to chips, then go on with the rest
static void orders(vector<double>& chips, vector<char>& placed, int place, double prob, vector<double>& money) {
    if (place >= (int)PRIZE.size()) return; double left = 0; for (size_t i = 0; i < chips.size(); i++) if (!placed[i]) left += chips[i];
    if (left <= 0) return;
    for (size_t i = 0; i < chips.size(); i++) { if (placed[i] || chips[i] <= 0) continue; double p = prob * chips[i] / left; money[i] += p * PRIZE[place]; placed[i] = 1; orders(chips, placed, place + 1, p, money); placed[i] = 0; }
}
// prize money for every seat from the chips after a hand; `start` are the chips before it
static vector<double> prizeMoney(const vector<double>& after, const vector<double>& start) {
    int n = (int)after.size(); vector<double> money(n, 0); vector<int> in, gone; for (int i = 0; i < n; i++) (after[i] > 1e-6 ? in : gone).push_back(i);
    vector<double> chips; for (int i : in) chips.push_back(after[i]); vector<char> placed(chips.size(), 0); vector<double> m(chips.size(), 0); orders(chips, placed, 0, 1.0, m);
    for (size_t k = 0; k < in.size(); k++) money[in[k]] = m[k];
    // seats knocked out in this hand: bigger starting stack finishes higher, equal stacks split the places they cover
    stable_sort(gone.begin(), gone.end(), [&](int a, int b) { return start[a] > start[b]; });
    for (size_t a = 0; a < gone.size();) { size_t b = a; double pool = 0; while (b < gone.size() && start[gone[b]] == start[gone[a]]) { size_t place = in.size() + b; pool += place < PRIZE.size() ? PRIZE[place] : 0; b++; }
        for (size_t k = a; k < b; k++) money[gone[k]] = pool / (double)(b - a); a = b; }
    return money;
}
// chip-by-chip payout: every chip level goes to the best hand among the seats that put that chip in
static void payoutSlow(const PState& s, const u32* rank, double* util);
static map<pair<int, u32>, array<double, MAXN>> seenPay;
// the result depends only on the spot and on which of the hands still in beat which, so it is worked out once per such case
static void payout(int id, const PState& s, const u32* rank, double* util) {
    u32 alive = ((1u << N) - 1) & ~s.folded, sig = 0; for (int a = 0; a < N; a++) for (int b = a + 1; b < N; b++) { int d = 0; if ((alive >> a & 1) && (alive >> b & 1)) d = rank[a] > rank[b] ? 1 : rank[a] < rank[b] ? 2 : 3; sig = sig * 4 + d; }
    auto key = make_pair(id, sig); auto it = seenPay.find(key); if (it == seenPay.end()) { array<double, MAXN> v{}; payoutSlow(s, rank, v.data()); it = seenPay.emplace(key, v).first; }
    for (int p = 0; p < N; p++) util[p] = it->second[p];
}
static void payoutSlow(const PState& s, const u32* rank, double* util) {
    int c[MAXN]; u32 alive = ((1u << N) - 1) & ~s.folded; int mx = 0; vector<double> got(N, 0);
    for (int p = 0; p < N; p++) { c[p] = (int)lround(s.bet[p] * UNIT); mx = max(mx, c[p]); }
    auto award = [&](double chips, int level) { u32 best = 0; int cnt = 0; for (int p = 0; p < N; p++) if ((alive >> p & 1) && c[p] >= level) { if (!cnt || rank[p] > best) { best = rank[p]; cnt = 1; } else if (rank[p] == best) cnt++; }
        for (int p = 0; p < N; p++) if ((alive >> p & 1) && c[p] >= level && rank[p] == best) got[p] += chips / cnt; };
    int low = 1 << 30; for (int p = 0; p < N; p++) if (alive >> p & 1) low = min(low, c[p]);
    award(s.dead, low);
    for (int lvl = 1; lvl <= mx; lvl++) { int n = 0; for (int p = 0; p < N; p++) if (c[p] >= lvl) n++; award((double)n / UNIT, lvl); }
    vector<double> after(N), start(N); for (int p = 0; p < N; p++) { start[p] = g.cfg.stack[p]; after[p] = start[p] - s.bet[p] - s.ante[p] + got[p]; if (after[p] < 1e-6) after[p] = 0; }
    vector<double> m = prizeMoney(after, start);
    if (BPOOL > 0) {   // a seat with nothing left is out; its head goes to the seat(s) that won the last chip it put in
        double paid = 0, chipsLeft = 0; for (int p = 0; p < N; p++) chipsLeft += after[p];
        for (int p = 0; p < N; p++) { if (!(alive >> p & 1) || after[p] > 0 || HEAD[p] <= 0) continue;
            vector<int> takers; u32 top = 0; for (int q = 0; q < N; q++) { if (q == p || !(alive >> q & 1) || c[q] < c[p]) continue; if (takers.empty() || rank[q] > top) { takers.assign(1, q); top = rank[q]; } else if (rank[q] == top) takers.push_back(q); }
            if (takers.empty()) continue; for (int q : takers) m[q] += HEAD[p] * CASHPART / takers.size(); paid += HEAD[p] * CASHPART; }
        for (int p = 0; p < N; p++) m[p] += (BPOOL - paid) * after[p] / chipsLeft; }
    for (int p = 0; p < N; p++) util[p] = m[p];
}
static void walk(int id, const int* cls, const u32* rank, const double* reach, double* util, double w) {
    PreNode& n = g.nodes[id];
    if (n.type != T_DECIDE) { if (n.type == T_FLOP) { fprintf(stderr, "this reference only handles push/fold trees\n"); exit(2); } payout(id, n.st, rank, util); return; }
    int p = n.player, nA = n.nA, c = cls[p]; double* r = &R[n.di][c * nA]; double sg[MAXA], sum = 0; for (int a = 0; a < nA; a++) { sg[a] = max(r[a], 0.0); sum += sg[a]; } for (int a = 0; a < nA; a++) sg[a] = sum > 0 ? sg[a] / sum : 1.0 / nA;
    double ua[MAXA][MAXN]; for (int q = 0; q < N; q++) util[q] = 0;
    for (int a = 0; a < nA; a++) { double nr[MAXN]; for (int q = 0; q < N; q++) nr[q] = reach[q]; nr[p] *= sg[a]; walk(n.child[a], cls, rank, nr, ua[a], w); for (int q = 0; q < N; q++) util[q] += sg[a] * ua[a][q]; }
    double others = 1; for (int q = 0; q < N; q++) if (q != p) others *= reach[q];
    for (int a = 0; a < nA; a++) { r[a] += w * others * (ua[a][p] - util[p]); A[n.di][c * nA + a] += w * reach[p] * sg[a]; }
}
int main(int argc, char** argv) {
    if (argc > 1 && !strcmp(argv[1], "numbers")) {
        struct T { vector<double> chips, prize; }; vector<T> ts = { {{50, 30, 20}, {50, 30, 20}}, {{5000, 3000, 1500, 500}, {50, 30, 20}}, {{10, 10, 10, 10}, {65, 35}}, {{40, 25, 20, 10, 5}, {40, 30, 20, 10}}, {{9, 8, 7, 6, 5, 4, 3, 2, 1}, {30, 20, 14, 10, 8, 6, 5, 4, 3}} };
        for (auto& t : ts) { PRIZE = t.prize; vector<double> m = prizeMoney(t.chips, t.chips); for (double x : m) printf("%.4f ", x); printf("\n"); }
        return 0; }
    initCards(); JV cj = parseJson(readFile(argv[1])); g.cfg = configFromJson(cj); if (!g.cfg.icm) { fprintf(stderr, "no prizes in this setup\n"); return 2; }
    g.buildTree(); N = g.N; long M = (argc > 2 ? atol(argv[2]) : 2) * 1000000L;
    { const JV* ic = cj.get("icm"); vector<float> pz = ic->arr("payouts", {}); for (float x : pz) PRIZE.push_back(x); }
    HEAD.assign(N, 0);
    if (const JV* b = cj.get("bounty")) { string kind = b->str("type", "ko");
        if (kind == "mystery") { double money = 0, left = 0; if (const JV* e = b->get("envelopes")) for (auto& x : e->a) { money += x.a[0].n * x.a[1].n; left += x.a[1].n; }
            if (left == 0) { left = b->num("count", 0); money = b->num("average", 0) * left; }
            if (b->num("live", 1) != 0) for (int p = 0; p < N; p++) HEAD[p] = money / left; BPOOL = money; }
        else { vector<float> h = b->arr("heads", {}); for (int p = 0; p < N; p++) { HEAD[p] = p < (int)h.size() ? h[p] : b->num("head", 0); BPOOL += HEAD[p]; } if (kind == "pko") CASHPART = b->num("cashShare", 0.5); }
        BPOOL = max(BPOOL, b->num("pool", 0)); }
    R.resize(g.nDecide); A.resize(g.nDecide); for (auto& n : g.nodes) if (n.type == T_DECIDE) { R[n.di].assign(NC * n.nA, 0); A[n.di].assign(NC * n.nA, 0); }
    Rng rng; rng.seed(777);
    for (long it = 1; it <= M; it++) { int deck[52]; for (int i = 0; i < 52; i++) deck[i] = i; for (int i = 0; i < 5 + 2 * N; i++) swap(deck[i], deck[i + rng.below(52 - i)]);
        int cls[MAXN]; u32 rank[MAXN]; for (int p = 0; p < N; p++) { int h[7] = {deck[0], deck[1], deck[2], deck[3], deck[4], deck[5 + 2 * p], deck[6 + 2 * p]}; rank[p] = evalCards(h, 7); cls[p] = HCLS[HIDX[h[5]][h[6]]]; }
        double reach[MAXN], util[MAXN]; for (int p = 0; p < N; p++) reach[p] = 1; walk(0, cls, rank, reach, util, (double)it); }
    for (int id = 0; id < (int)g.nodes.size(); id++) { PreNode& n = g.nodes[id]; if (n.type != T_DECIDE) continue; string path; { vector<char> v; for (int x = id; g.nodes[x].parent >= 0; x = g.nodes[x].parent) v.push_back(actLetter(g.nodes[g.nodes[x].parent].atype, g.nodes[x].pact)); path.assign(v.rbegin(), v.rend()); }
        printf("{\"path\":\"%s\",\"seat\":%d,\"acts\":[", path.c_str(), n.player); for (int a = 0; a < n.nA; a++) printf("%s[%d,%.3f]", a ? "," : "", n.atype[a], n.ato[a]); printf("],\"strat\":[");
        for (int c = 0; c < NC; c++) { double s = 0; for (int a = 0; a < n.nA; a++) s += A[n.di][c * n.nA + a]; for (int a = 0; a < n.nA; a++) printf("%s%.4f", c + a ? "," : "", s > 0 ? A[n.di][c * n.nA + a] / s : 1.0 / n.nA); } printf("]}\n"); }
    return 0;
}
