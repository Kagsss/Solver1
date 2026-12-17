// Command-line tool around the engine: tree sizes, solving, dumping results, self-tests.
#include "engine.h"
static string readFile(const string& p) { FILE* f = fopen(p.c_str(), "rb"); if (!f) return ""; string s; char b[65536]; size_t k; while ((k = fread(b, 1, sizeof b, f)) > 0) s.append(b, k); fclose(f); return s; }
static string pathOf(const Game& g, int id) { vector<string> parts; for (int x = id; g.nodes[x].parent >= 0; x = g.nodes[x].parent) { const PreNode& p = g.nodes[g.nodes[x].parent]; parts.push_back(string(1, actLetter(p.atype, g.nodes[x].pact))); } string s; for (auto it = parts.rbegin(); it != parts.rend(); ++it) s += *it; return s; }
static void treeStats(Game& g) {
    int byType[4] = {0}; for (auto& n : g.nodes) byType[n.type]++; int np[MAXN + 1] = {0}; for (auto& n : g.nodes) if (n.type == T_FLOP) np[__builtin_popcount((u32)(((1 << g.N) - 1) & ~n.st.folded))]++;
    printf("nodes %zu  decisions %d  foldwins %d  flop-terminals %d  allin-showdowns %d\n", g.nodes.size(), byType[0], byType[1], byType[2], byType[3]);
    printf("flops by players:"); for (int k = 2; k <= g.N; k++) printf(" %d-way:%d", k, np[k]); printf("\n");
}
// ---- chip accounting self-test: an independent chip-by-chip payout
static bool chipTest(int rounds) {
    Rng r; r.seed(99); int bad = 0;
    for (int it = 0; it < rounds; it++) {
        Config cfg; cfg.N = 2 + r.below(8); int N = cfg.N; cfg.rakePct = r.below(2) ? 0.05f : 0; cfg.rakeCap = 3; cfg.noFlopNoDrop = true; bool flop = r.below(2);
        int c[MAXN], rk[MAXN]; float cf[MAXN]; u32 alive = 0; int dead = r.below(3) ? 0 : (int)r.below(10);
        for (int j = 0; j < N; j++) { c[j] = r.below(4) ? (int)r.below(30) : 0; rk[j] = r.below(5); if (r.below(3)) alive |= 1u << j; }
        if (!alive) alive = 1; // folded seats never put in more than the biggest live seat
        int topLive = 0; for (int j = 0; j < N; j++) if (alive >> j & 1) topLive = max(topLive, c[j]); for (int j = 0; j < N; j++) if (!(alive >> j & 1)) c[j] = min(c[j], topLive);
        for (int j = 0; j < N; j++) cf[j] = (float)c[j];
        // reference: hand out chips one level at a time
        double pay[MAXN] = {0}, contested = 0; double share[MAXN] = {0}; int mx = 0; for (int j = 0; j < N; j++) mx = max(mx, c[j]);
        auto award = [&](double chips, int level, bool rakeable) { int best = -1, cnt = 0; for (int j = 0; j < N; j++) if ((alive >> j & 1) && c[j] >= level) { if (rk[j] > best) { best = rk[j]; cnt = 1; } else if (rk[j] == best) cnt++; }
            for (int j = 0; j < N; j++) if ((alive >> j & 1) && c[j] >= level && rk[j] == best) { if (rakeable) share[j] += chips / cnt; else pay[j] += chips / cnt; } if (rakeable) contested += chips; };
        int low = 1 << 30; for (int j = 0; j < N; j++) if (alive >> j & 1) low = min(low, c[j]);
        if (dead) award(dead, low, true);
        for (int lvl = 1; lvl <= mx; lvl++) { int contributors = 0; for (int j = 0; j < N; j++) if (c[j] >= lvl) contributors++; award(contributors, lvl, contributors >= 2); }
        double rake = flop ? min((double)cfg.rakeCap, cfg.rakePct * contested) : 0, total = 0, in = dead; for (int j = 0; j < N; j++) in += c[j];
        for (int j = 0; j < N; j++) { pay[j] += contested > 0 ? share[j] * (contested - rake) / contested : 0; total += pay[j]; }
        double tot2 = 0; bool ok = fabs(total + rake - in) < 1e-6;
        for (int j = 0; j < N; j++) { float got = settleFor(cfg, j, cf, alive, (float)dead, rk, flop, nullptr); tot2 += got; if (fabs(got - pay[j]) > 1e-3) ok = false; }
        if (fabs(tot2 + rake - in) > 1e-3) ok = false;
        if (!ok) { if (bad++ < 5) { printf("MISMATCH N=%d dead=%d flop=%d rake=%.3f\n", N, dead, flop, rake); for (int j = 0; j < N; j++) printf("  seat %d c=%d alive=%d rk=%d ref=%.4f got=%.4f\n", j, c[j], (int)(alive >> j & 1), rk[j], pay[j], settleFor(cfg, j, cf, alive, (float)dead, rk, flop, nullptr)); } }
    }
    printf("chip test: %d random pots, %d mismatches\n", rounds, bad); return bad == 0;
}
// every line of the tree must keep chips whole: stacks + bets + antes add up to the starting stacks
static bool treeChipCheck(Game& g) { int bad = 0; double start = 0; for (int p = 0; p < g.N; p++) start += g.cfg.stack[p];
    for (auto& n : g.nodes) { double t = 0; for (int p = 0; p < g.N; p++) t += n.st.stack[p] + n.st.bet[p] + n.st.ante[p]; if (fabs(t - start) > 1e-3) bad++; double d = 0; for (int p = 0; p < g.N; p++) d += n.st.ante[p]; if (fabs(d - n.st.dead) > 1e-4) bad++; }
    printf("tree chip check: %zu nodes, %d bad\n", g.nodes.size(), bad); return bad == 0; }
static void dump(Solver& S, FILE* out, int maxDepth) {
    Game& g = S.g; vector<float> sg(NC * MAXA), reach(NC);
    for (int id = 0; id < (int)g.nodes.size(); id++) { PreNode& n = g.nodes[id]; if (n.type != T_DECIDE) continue; string path = pathOf(g, id); if ((int)path.size() > maxDepth) continue;
        S.avgStrategy(id, sg.data()); S.ownReach(id, n.player, reach.data()); const double* E = &S.evs[S.off[n.di]]; const double* En = &S.evn[(size_t)n.di * NC];
        fprintf(out, "{\"id\":%d,\"path\":\"%s\",\"seat\":%d,\"pos\":\"%s\",\"acts\":[", id, path.c_str(), n.player, g.names[n.player].c_str());
        for (int a = 0; a < n.nA; a++) fprintf(out, "%s[%d,%.3f]", a ? "," : "", n.atype[a], n.ato[a]);
        fprintf(out, "],\"reach\":["); for (int c = 0; c < NC; c++) fprintf(out, "%s%.4f", c ? "," : "", reach[c]);
        fprintf(out, "],\"strat\":["); for (int i = 0; i < NC * n.nA; i++) fprintf(out, "%s%.4f", i ? "," : "", sg[i]);
        fprintf(out, "],\"ev\":["); for (int c = 0; c < NC; c++) for (int a = 0; a < n.nA; a++) fprintf(out, "%s%.4f", c + a ? "," : "", En[c] > 0 ? E[c * n.nA + a] / En[c] : 0.0);
        fprintf(out, "]}\n"); }
}
static void summary(Solver& S, int maxDepth) {
    Game& g = S.g; vector<float> sg(NC * MAXA), reach(NC); static const char* AN[5] = {"fold", "check", "call", "raise", "allin"};
    for (int id = 0; id < (int)g.nodes.size(); id++) { PreNode& n = g.nodes[id]; if (n.type != T_DECIDE) continue; string path = pathOf(g, id); if ((int)path.size() > maxDepth) continue;
        S.avgStrategy(id, sg.data()); S.ownReach(id, n.player, reach.data()); double tot = 0, act[MAXA] = {0}; for (int c = 0; c < NC; c++) { double w = CLS_COMBOS[c] * reach[c]; tot += w; for (int a = 0; a < n.nA; a++) act[a] += w * sg[c * n.nA + a]; }
        printf("%-10s %-4s range %5.1f%% :", path.empty() ? "(start)" : path.c_str(), g.names[n.player].c_str(), 100 * tot / 1326); for (int a = 0; a < n.nA; a++) printf("  %s %.1f %5.1f%%", AN[n.atype[a]], n.ato[a], tot > 0 ? 100 * act[a] / tot : 0); printf("\n"); }
}
int main(int argc, char** argv) {
    initEngine(); string cmd = argc > 1 ? argv[1] : "";
    if (cmd == "chiptest") return chipTest(argc > 2 ? atoi(argv[2]) : 200000) ? 0 : 1;
    if (cmd == "squidtest") { // the squid value table against a plain simulation of random pot winners
        Rng r; r.seed(31); double worst = 0, worstSum = 0;
        for (int t = 0; t < 40; t++) { int N = 3 + r.below(6); double X = 1 + r.below(10); vector<int> have(N, 0); int m = N; for (int p = 0; p < N && m > 2; p++) if (r.below(2)) { have[p] = 1; m--; }
            string js = "{\"players\":" + to_string(N) + ",\"squid\":{\"value\":" + to_string(X) + ",\"have\":["; for (int p = 0; p < N; p++) js += (p ? "," : "") + to_string(have[p]); js += "]}}"; Config c = configFromJson(parseJson(js));
            auto simulate = [&](vector<int> h, vector<double>& out) { out.assign(N, 0); const int R = 200000; for (int k = 0; k < R; k++) { vector<int> x = h; int left = 0; for (int p = 0; p < N; p++) if (!x[p]) left++; while (left > 1) { int w = r.below(N); if (!x[w]) { x[w] = 1; left--; } } for (int p = 0; p < N; p++) out[p] += x[p] ? X : -(N - 1) * X; } for (int p = 0; p < N; p++) out[p] /= R; };
            vector<double> before; simulate(have, before);
            for (int w = 0; w < N; w++) { if (have[w]) continue; vector<int> h2 = have; h2[w] = 1; vector<double> after; simulate(h2, after); double sum = 0; for (int i = 0; i < N; i++) { worst = max(worst, fabs((after[i] - before[i]) - c.bonus[w][i]) / X); sum += c.bonus[w][i]; } worstSum = max(worstSum, fabs(sum)); break; } }
        printf("squid test: 40 random tables; largest gap between the value table and simulation %.3f of one squid; payments add to zero within %.5f\n", worst, worstSum); return worst < 0.05 && worstSum < 1e-3 ? 0 : 1; }
    if (cmd == "squidtest2") { // the general squid table: vanilla must equal the old formula; progressive against a plain simulation
        Rng r; r.seed(77); double worstV = 0; int nv = 0;
        for (int N = 3; N <= 9; N++) for (int mask = 0; mask < (1 << N); mask++) { if (N - __builtin_popcount(mask) < 2) continue; double X = 1 + (mask % 7);
            string hv; for (int p = 0; p < N; p++) hv += (p ? "," : "") + to_string(mask >> p & 1);
            Config a = configFromJson(parseJson("{\"players\":" + to_string(N) + ",\"squid\":{\"value\":" + to_string(X) + ",\"have\":[" + hv + "]}}"));
            Config b = configFromJson(parseJson("{\"players\":" + to_string(N) + ",\"squidGame\":{\"value\":" + to_string(X) + ",\"have\":[" + hv + "]}}"));
            for (int w = 0; w < N; w++) for (int i = 0; i < N; i++) worstV = max(worstV, (double)fabs(a.bonus[w][i] - b.bonus[w][i]) / X); nv++; }
        double worst = 0, worstSum = 0; int np = 0;
        for (int t = 0; t < 60; t++) { SquidRules R; R.N = 3 + r.below(6); R.X = 1 + r.below(10); R.total = 2 + r.below(2 * R.N); R.cap = r.below(3) == 0 ? 0 : 1 + r.below(4); R.first = 1 + (r.below(4) == 0 ? 1 + r.below(2) : 0); R.rising = r.below(2);
            SquidTable T(R); R = T.R; int N = R.N; vector<int> k(N, 0); int give = r.below(R.total); for (int q = 0; q < give; q++) { int w = r.below(N); if (T.award(k, w) > 0) k[w] += T.award(k, w); }
            if (T.over(k)) continue; vector<vector<double>> d; T.deltas(k, d);
            auto simulate = [&](const vector<int>& k0, vector<double>& out) { out.assign(N, 0); const int RUNS = 200000; for (int q = 0; q < RUNS; q++) { vector<int> x = k0; while (!T.over(x)) { int w = r.below(N); int a = T.award(x, w); if (a > 0) x[w] += a; }
                    int zeros = 0; double pool = 0; for (int p = 0; p < N; p++) { if (!x[p]) zeros++; else pool += T.worth(x[p]); } for (int p = 0; p < N; p++) out[p] += x[p] ? R.X * T.worth(x[p]) * zeros : -R.X * pool; } for (int p = 0; p < N; p++) out[p] /= RUNS; };
            vector<double> before, after; simulate(k, before); int w = r.below(N); while (T.award(k, w) <= 0) w = (w + 1) % N; vector<int> k2 = k; k2[w] += T.award(k, w); simulate(k2, after);
            double scale = 0, sum = 0; for (int i = 0; i < N; i++) scale = max(scale, fabs(d[w][i])); scale = max(scale, R.X);
            for (int i = 0; i < N; i++) { worst = max(worst, fabs((after[i] - before[i]) - d[w][i]) / scale); sum += d[w][i]; } worstSum = max(worstSum, fabs(sum)); np++; }
        printf("squid test 2: vanilla, %d tables (3 to 9 players, every pattern of holders): largest difference from the old formula %.6f of one squid\n", nv, worstV);
        printf("squid test 2: progressive, %d random rule sets and states: largest gap between the table and simulation %.3f of the biggest payment; payments add to zero within %.5f\n", np, worst, worstSum);
        return worstV < 1e-4 && worst < 0.05 && worstSum < 1e-6 ? 0 : 1; }
    if (cmd == "icmtest") { // prize shares: fixed stack sets (to compare with the reference program) and random ones against a plain simulation of who goes out next
        auto show = [](vector<double> st, vector<float> pz) { Config c; c.N = (int)st.size(); for (int i = 0; i < c.N; i++) c.stack[i] = (float)st[i]; c.payouts = pz; c.icm = true; double eq[MAXN]; icmAfterHand(c, st.data(), eq); for (int i = 0; i < c.N; i++) printf("%.4f ", eq[i]); printf("\n"); };
        if (argc > 2 && !strcmp(argv[2], "numbers")) { show({50, 30, 20}, {50, 30, 20}); show({5000, 3000, 1500, 500}, {50, 30, 20}); show({10, 10, 10, 10}, {65, 35}); show({40, 25, 20, 10, 5}, {40, 30, 20, 10}); show({9, 8, 7, 6, 5, 4, 3, 2, 1}, {30, 20, 14, 10, 8, 6, 5, 4, 3}); return 0; }
        Rng r; r.seed(77); double worst = 0, worstSum = 0;
        for (int t = 0; t < 30; t++) { int N = 2 + r.below(8), np = 1 + r.below(N); double st[MAXN], eq[MAXN], T = 0, P = 0; vector<float> pz; for (int k = 0; k < np; k++) pz.push_back((float)(1 + r.below(50))); sort(pz.rbegin(), pz.rend()); for (float x : pz) P += x;
            for (int i = 0; i < N; i++) { st[i] = 1 + r.below(60); T += st[i]; } icmShares(st, N, pz.data(), np, eq); double sum = 0; for (int i = 0; i < N; i++) sum += eq[i]; worstSum = max(worstSum, fabs(sum - P) / P);
            // simulation: the next place goes to a seat picked in proportion to its chips among the seats not placed yet
            vector<double> sim(N, 0); const int R = 300000; for (int k = 0; k < R; k++) { bool used[MAXN] = {false}; double left = T; for (int pl = 0; pl < np; pl++) { double u = r.unit() * left; int w = -1; for (int i = 0; i < N; i++) if (!used[i]) { w = i; u -= st[i]; if (u < 0) break; } used[w] = true; left -= st[w]; sim[w] += pz[pl]; } }
            for (int i = 0; i < N; i++) worst = max(worst, fabs(sim[i] / R - eq[i]) / P); }
        printf("prize share test: 30 random tables; largest gap between the formula and simulation %.4f of the prize pool; shares add up to the prize pool within %.6f\n", worst, worstSum); return worst < 0.004 && worstSum < 1e-9 ? 0 : 1; }
    if (cmd == "tabletest") { // the stored flop and turn tables against a direct count on random boards
        if (!loadTables(argc > 2 ? argv[2] : "preflop_tables.bin")) { printf("no tables\n"); return 1; } Rng r; r.seed(5); double worstT = 0, worstF = 0; vector<u32> rk(NH); vector<float> hs(NH);
        for (int it = 0; it < 60; it++) { int b[5]; for (int i = 0; i < 4; i++) { again: b[i] = r.below(52); for (int j = 0; j < i; j++) if (b[j] == b[i]) goto again; }
            vector<double> se(NH, 0); vector<int> n(NH, 0); for (int c = 0; c < 52; c++) { if (c == b[0] || c == b[1] || c == b[2] || c == b[3]) continue; b[4] = c; riverStrength(b, rk.data(), hs.data()); for (int h = 0; h < NH; h++) if (hs[h] >= 0) { se[h] += hs[h]; n[h]++; } }
            int perm; int ti = TURNIDX[canonKey(b, 4, &perm)]; for (int h = 0; h < NH; h++) if (n[h]) worstT = max(worstT, fabs(se[h] / n[h] - TURN_E[(size_t)ti * NH + PHAND[perm][h]] / 254.0));
            if (it < 12) { vector<double> sf(NH, 0); vector<int> nf(NH, 0); for (int t = 0; t < 52; t++) { if (t == b[0] || t == b[1] || t == b[2]) continue; for (int c = t + 1; c < 52; c++) { if (c == b[0] || c == b[1] || c == b[2]) continue; int bb[5] = {b[0], b[1], b[2], t, c}; riverStrength(bb, rk.data(), hs.data()); for (int h = 0; h < NH; h++) if (hs[h] >= 0) { sf[h] += hs[h]; nf[h]++; } } }
                int fi = FLOPIDX[canonKey(b, 3, &perm)]; for (int h = 0; h < NH; h++) if (nf[h]) worstF = max(worstF, fabs(sf[h] / nf[h] - FLOP_E[(size_t)fi * NH + PHAND[perm][h]] / 254.0)); } }
        printf("table test: largest error on 60 random turns %.4f, on 12 random flops %.4f (one stored step is 0.0039)\n", worstT, worstF); return worstT < 0.006 && worstF < 0.012 ? 0 : 1; }
    if (argc < 3) { printf("usage: pre tree|solve|show|dump cfg.json|file.sol ...\n"); return 1; }
    if (cmd == "tree") { Game g; g.cfg = configFromJson(parseJson(readFile(argv[2]))); g.buildTree(); treeStats(g); bool ok = treeChipCheck(g); if (argc > 3) for (int id = 0; id < (int)g.nodes.size() && id < atoi(argv[3]); id++) { auto& n = g.nodes[id]; printf("%d %s type %d seat %d:", id, pathOf(g, id).c_str(), n.type, n.player); for (int a = 0; a < n.nA; a++) printf(" %d/%.2f", n.atype[a], n.ato[a]); printf("\n"); } return ok ? 0 : 1; }
    if (cmd == "solve") { string cj = readFile(argv[2]); Solver S; S.cfg = configFromJson(parseJson(cj)); string out = argc > 3 ? argv[3] : "out.sol"; string resume; for (int i = 4; i < argc; i++) if (!strcmp(argv[i], "--resume")) resume = out;
        if (!S.prepare(S.cfg.threads, [](double p) { fprintf(stderr, "\r  tables %3.0f%%", 100 * p); })) { printf("tree too big\n"); return 1; } treeStats(S.g);
        if (!resume.empty() && S.load(resume)) printf("resumed at %llu iterations\n", (unsigned long long)S.iters.load());
        u64 last = S.iters.load(); double lastT = S.elapsed, lastPrint = -100;
        S.run([&] { if (S.elapsed - lastPrint < 10) return; lastPrint = S.elapsed; u64 it = S.iters.load(); double g[MAXN]; S.deviationGain(g); double mx = 0; for (int p = 0; p < S.N; p++) mx = max(mx, g[p]);
            printf("%7.0fs  %10llu deals  %7.0f/s  postflop %6.1f MB (%llu nodes)  gain %.2f /100\n", S.elapsed.load(), (unsigned long long)it, (it - last) / max(1e-9, S.elapsed - lastT), S.postBytes.load() / 1048576.0, (unsigned long long)S.postNodes.load(), mx); fflush(stdout); last = it; lastT = S.elapsed; });
        S.save(out, cj, true); summary(S, 2); return 0; }
    if (cmd == "post") { // debug: current postflop strategy by hand group along one line; usage: pre post file.sol <preflop path> [postflop action indexes]
        string cj; u64 it; double secs; if (!Solver::readHeader(argv[2], cj, it, secs)) return 1; Solver S; S.cfg = configFromJson(parseJson(cj)); S.prepare(1, nullptr); S.load(argv[2]); string want = argc > 3 ? argv[3] : "";
        int id = -1; for (int i = 0; i < (int)S.g.nodes.size(); i++) if (S.g.nodes[i].type == T_FLOP && pathOf(S.g, i) == want) id = i; if (id < 0) { printf("no such flop line\n"); return 1; }
        PreNode& n = S.g.nodes[id]; const PState& ps = n.st; PS st; memset(&st, 0, sizeof st); u16 alive = (u16)(((1 << S.N) - 1) & ~ps.folded); for (int j = 0; j < S.N; j++) { st.contrib[j] = ps.bet[j]; st.stack[j] = ps.stack[j]; }
        st.dead = ps.dead; st.alive = alive; st.allin = (u16)(ps.allin & alive); st.street = 1; st.lastInc = S.cfg.bb; st.need = (u16)(alive & ~st.allin); st.np = (int8_t)min(4, __builtin_popcount((u32)alive)); st.toAct = (int8_t)S.firstPost(st);
        PNode* nd = n.root.load(); string seq = argc > 4 ? argv[4] : ""; static const char* AN[5] = {"fold", "check", "call", "bet", "allin"};
        for (size_t k = 0; k <= seq.size(); k++) { if (!nd) { printf("line never reached\n"); return 0; } PAct acts[MAXA]; int nA = S.postActions(st, acts); int nb = st.street == 1 ? S.nbF : st.street == 2 ? S.nbT : S.nbR; float pot = st.dead; for (int j = 0; j < S.N; j++) pot += st.contrib[j];
            printf("street %d, %s to act, pot %.1f:", st.street, S.g.names[st.toAct].c_str(), pot); for (int a = 0; a < nA; a++) printf("  [%d]%s %.1f", a, AN[acts[a].type], acts[a].put); printf("\n");
            if (k == seq.size()) { for (int b = 0; b < nb; b++) { float sg[MAXA]; Solver::regretMatch(nd->reg + b * nA, nA, sg); printf("  group %2d:", b); for (int a = 0; a < nA; a++) printf(" %5.1f%%", 100 * sg[a]); printf("   regrets"); for (int a = 0; a < nA; a++) printf(" %10.3g", nd->reg[b * nA + a]); printf("\n"); } break; }
            int a = seq[k] - '0'; if (a < 0 || a >= nA) return 1; PNode* nx = nd->ch[a].load(); int res = S.applyPost(st, acts[a]); if (res) { printf("hand over (%d)\n", res); return 0; } nd = nx; }
        return 0; }
    if (cmd == "gain") { // how far a saved solve is from settled: estimated gain per 100 hands from switching single preflop decisions
        string cj; u64 it; double secs; if (!Solver::readHeader(argv[2], cj, it, secs)) { printf("cannot read %s\n", argv[2]); return 1; } Solver S; S.cfg = configFromJson(parseJson(cj)); S.cfg.memLimitMB = 0; S.prepare(1, nullptr); S.load(argv[2]);
        double g[MAXN]; S.deviationGain(g); double mx = 0; for (int p = 0; p < S.N; p++) mx = max(mx, g[p]); printf("%llu deals  gain %.3f bb/100 (largest seat)\n", (unsigned long long)it, mx); return 0; }
    if (cmd == "charts") { // chart data for the chart browser, the same spots the app's Charts tab reads: pre charts file.sol > file.json
        string cj; u64 it; double secs; if (!Solver::readHeader(argv[2], cj, it, secs)) { fprintf(stderr, "cannot read %s\n", argv[2]); return 1; } Solver S; JV jc = parseJson(cj); S.cfg = configFromJson(jc); S.cfg.memLimitMB = 0; S.prepare(1, nullptr); S.load(argv[2]);
        Game& g = S.g; int N = g.N; double gn[MAXN]; S.deviationGain(gn); double mx = 0; for (int p = 0; p < N; p++) mx = max(mx, gn[p]);
        auto label = [&](const PreNode& n, int a) -> string { char b[48]; int t = n.atype[a]; if (t == A_FOLD) return "Fold"; if (t == A_CHECK) return "Check"; if (t == A_CALL) { if (n.st.nRaises == 0) return "Limp"; snprintf(b, sizeof b, "Call %g", round(n.ato[a] * 100) / 100); return b; }
            if (t == A_ALLIN) { snprintf(b, sizeof b, "All-in %g", round(n.ato[a] * 100) / 100); return b; } snprintf(b, sizeof b, "Raise %g", round(n.ato[a] * 100) / 100); return b; };
        auto walk = [&](map<int, vector<int>> plan, int hero, string& said) -> int { int id = 0; for (int k = 0; k < 40; k++) { const PreNode& n = g.nodes[id]; if (n.type != T_DECIDE) return -1; int s = n.player; vector<int>& q = plan[s]; if (s == hero && q.empty()) return id;
                int want = q.empty() ? A_FOLD : q.front(); if (!q.empty()) q.erase(q.begin()); int a = -1; for (int i = 0; i < n.nA; i++) if (n.atype[i] == want) { a = i; break; } if (a < 0 && want == A_FOLD) for (int i = 0; i < n.nA; i++) if (n.atype[i] == A_CHECK) { a = i; break; } if (a < 0) return -1;
                int t = n.atype[a]; if (t != A_FOLD && t != A_CHECK) { char b[64]; if (t == A_CALL) snprintf(b, sizeof b, "%s", n.st.nRaises == 0 ? "limps" : "calls"); else if (t == A_ALLIN) snprintf(b, sizeof b, "is all-in"); else snprintf(b, sizeof b, "raises to %g", round(n.ato[a] * 100) / 100); said += (said.empty() ? "" : ", ") + g.names[s] + " " + b; }
                id = n.child[a]; } return -1; };
        string title = argc > 3 ? argv[3] : jc.str("name", argv[2]); string out = "{\"title\":\"" + title + "\",\"note\":\"" + to_string((unsigned long long)it) + " hands dealt \\u00b7 "; { char b[64]; snprintf(b, sizeof b, "%.2f bb/100 left to gain", mx); out += b; }
        out += "\",\"seats\":["; for (int p = 0; p < N; p++) out += string(p ? "," : "") + "\"" + g.names[p] + "\""; out += "],\"spots\":{"; bool first = true; int count = 0;
        auto add = [&](const string& key, map<int, vector<int>> plan, int hero) { string said; int id = walk(plan, hero, said); if (id < 0) return; const PreNode& n = g.nodes[id]; int nA = n.nA; if (nA < 2) return; vector<float> sg(NC * nA), reach(NC); S.avgStrategy(id, sg.data()); S.ownReach(id, hero, reach.data());
            out += string(first ? "" : ",") + "\"" + key + "\":{\"line\":\"" + g.names[hero] + (said.empty() ? " first in" : " \\u00b7 " + said) + "\",\"acts\":["; first = false; count++;
            for (int a = 0; a < nA; a++) out += string(a ? "," : "") + "{\"t\":" + to_string(n.atype[a]) + ",\"label\":\"" + label(n, a) + "\"}"; out += "],\"reach\":[";
            for (int c = 0; c < NC; c++) out += string(c ? "," : "") + to_string((int)lround(100 * reach[c])); out += "],\"strat\":["; for (int i = 0; i < NC * nA; i++) out += string(i ? "," : "") + to_string((int)lround(100 * sg[i])); out += "]}"; };
        for (int h = 0; h < N; h++) { if (h < N - 1) add("fi:" + to_string(h), {}, h);
            for (int o = 0; o < N; o++) { string ho = to_string(h) + ":" + to_string(o);
                if (o < h) { add("vo:" + ho, {{o, {A_RAISE}}}, h); add("vl:" + ho, {{o, {A_CALL}}}, h); for (int c = o + 1; c < h; c++) { add("vc:" + ho + ":" + to_string(c), {{o, {A_RAISE}}, {c, {A_CALL}}}, h); add("vm:" + ho + ":" + to_string(c), {{o, {A_CALL}}, {c, {A_CALL}}}, h); } }
                if (o > h) { add("v3:" + ho, {{h, {A_RAISE}}, {o, {A_RAISE}}}, h); add("vr:" + ho, {{h, {A_CALL}}, {o, {A_RAISE}}}, h); } } }
        out += "}}"; fputs(out.c_str(), stdout); fprintf(stderr, "%d spots\n", count); return 0; }
    if (cmd == "show" || cmd == "dump") { string cj; u64 it; double secs; if (!Solver::readHeader(argv[2], cj, it, secs)) { printf("cannot read %s\n", argv[2]); return 1; } Solver S; S.cfg = configFromJson(parseJson(cj)); S.cfg.memLimitMB = 0; S.prepare(1, nullptr); S.load(argv[2]);
        int depth = argc > 3 ? atoi(argv[3]) : 99; if (cmd == "show") { printf("%llu deals, %.0f s\n", (unsigned long long)it, secs); summary(S, depth); } else dump(S, stdout, depth); return 0; }
    return 1;
}
