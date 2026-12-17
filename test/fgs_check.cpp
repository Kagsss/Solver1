// Checks for the one-hand-ahead values (FGS).
//  1. The "what is the hand worth to every seat" estimate (rootFlow) against the EV the solver itself keeps for the first
//     seat to act, and the seats' values adding up to nothing (prize money only changes hands).
//  2. The table of future values built twice, with different numbers of dealt hands: how far the two tables are apart
//     and how far they are from plain prize values, in percent of the prize pool.
// usage: fgs_check cfg.json [deals for check 1] [only1]
#include "../src/engine.h"
static string readFile(const string& p) { FILE* f = fopen(p.c_str(), "rb"); if (!f) return ""; string s; char b[65536]; size_t k; while ((k = fread(b, 1, sizeof b, f)) > 0) s.append(b, k); fclose(f); return s; }
int main(int argc, char** argv) {
    initEngine(); JV cj = parseJson(readFile(argv[1])); u64 n = argc > 2 ? (u64)atof(argv[2]) : 2000000;
    { Solver S; S.cfg = configFromJson(cj); S.cfg.fgs = 0; S.cfg.pushFold = true; S.log = [](const string&) {}; S.prepare(1, nullptr); S.solveInline(n); double flow[MAXN]; S.rootFlow(n, flow);
      // root EV of the first seat from the solver's own sums
      const PreNode& r = S.g.nodes[0]; vector<float> sg(NC * r.nA); S.avgStrategy(0, sg.data()); vector<double> E(NC * MAXA), En(NC); S.nodeEv(0, E.data(), En.data());
      // solveInline does not collect EVs; collect them now with the strategy as it stands
      { unique_ptr<Solver::Ctx> cx(new Solver::Ctx); cx->rng.seed(99); cx->ar.buf.resize((size_t)1 << 18); unique_ptr<Deal> d(new Deal); for (u64 it = 0; it < n / 4; it++) S.iteration(*cx, *d, 1.0f, true); }
      S.nodeEv(0, E.data(), En.data()); double ev = 0, w = 0; for (int c = 0; c < NC; c++) if (En[c] > 0) { double e = 0; for (int a = 0; a < r.nA; a++) e += sg[c * r.nA + a] * E[c * r.nA + a] / En[c]; ev += CLS_COMBOS[c] * e; w += CLS_COMBOS[c]; }
      double sum = 0; printf("check 1: value of the hand per seat, %% of the prize pool:"); for (int j = 0; j < S.N; j++) { printf(" %+.4f", flow[j]); sum += flow[j]; }
      printf("\n         they add up to %+.5f; first seat %+.4f against %+.4f from the solver's own EV sums\n", sum, flow[r.player], ev / w); }
    if (argc > 3) return 0;   // any third word: check 1 only
    array<float, MAXN> first[2][Solver::FGS_MAX_STATES]; vector<u64> keys; double secs[2]; int states = 0; double plainGap = 0;
    for (int t = 0; t < 2; t++) { Solver S; S.cfg = configFromJson(cj); S.cfg.fgs = 1; S.cfg.fgsDeals = t ? 800000 : 200000; S.log = [](const string&) {}; S.prepare(1, nullptr);
        auto t0 = chrono::steady_clock::now(); if (!S.fgsBuild(S.cfg.threads)) { printf("check 2: %s\n", S.fgsNote.c_str()); return 1; } secs[t] = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
        vector<u64> k; for (auto& kv : S.fgsTab) k.push_back(kv.first); sort(k.begin(), k.end()); states = (int)k.size(); for (int i = 0; i < states; i++) first[t][i] = S.fgsTab[k[i]];
        if (t) { // distance from plain values: rebuild the plain value of every ending
            unordered_map<u64, Solver::EndState> seen; for (auto& nd : S.g.nodes) { const PState& s = nd.st; u32 alive = (u32)(((1 << S.N) - 1) & ~s.folded); Solver::EndState e; int rk[MAXN] = {0};
                if (nd.type == T_FOLDWIN) { S.endOf(s.bet, alive, s.dead, s.ante, rk, false, e); auto f = S.fgsTab.find(e.key); double eq[MAXN]; S.endMoney(e, eq); for (int j = 0; j < S.N; j++) plainGap = max(plainGap, fabs((eq[j] - S.icmStart[j]) * S.icmScale - f->second[j])); } } } }
    double worst = 0, mean = 0; int cnt = 0; for (int i = 0; i < states; i++) for (int j = 0; j < MAXN; j++) { double d = fabs(first[0][i][j] - first[1][i][j]); worst = max(worst, d); mean += d; cnt++; }
    printf("check 2: %d future tables; built in %.0f s with 200,000 hands each and %.0f s with 800,000\n", states, secs[0], secs[1]);
    printf("         the two tables differ by %.4f%% of the prize pool on average, %.4f%% at most\n", mean / cnt * MAXN / max(1, (int)configFromJson(cj).N), worst);
    printf("         looking ahead moves a fold-out ending by up to %.3f%% of the prize pool against plain prize values\n", plainGap);
    return 0;
}
