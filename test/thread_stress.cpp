// Threading checks on a real solve. While workers run, the solve thread writes checkpoints and a second thread
// reads results the way the page does. Then it checks:
//   1. every mid-run checkpoint is one moment of the solve (a sum that is exact only between two deals),
//   2. the postflop node and byte counters equal what is really stored, and the memory limit was never passed,
//   3. a solve that ended by itself runs again when continued.
// Build with -fsanitize=thread to look for data races. usage: thread_stress [threads=4] [seconds=4] [memLimitMB=0 (no limit test)]
// For the original engine: -DBASE -DHEADER='"path/engine.h"'
#ifndef HEADER
#define HEADER "../src/engine.h"
#endif
#include HEADER
static void walk(const Solver& S, PNode* n, u64& nodes, u64& bytes) { if (!n) return; int nb = n->street == 1 ? S.nbF : n->street == 2 ? S.nbT : S.nbR; nodes++; bytes += sizeof(PNode) + sizeof(float) * nb * n->nA; for (int a = 0; a < n->nA; a++) walk(S, n->ch[a].load(), nodes, bytes); }
// the first seat meets the root once per deal with every hand it could hold, so this sum is known exactly between deals
static double rootGap(const string& file, int nv) {
    FILE* f = fopen(file.c_str(), "rb"); if (!f) return -1; u32 magic, len; if (fread(&magic, 4, 1, f) != 1 || fread(&len, 4, 1, f) != 1) return -1; fseek(f, len, SEEK_CUR);
    u64 it, n; double el, aw; if (fread(&it, 8, 1, f) != 1 || fread(&el, 8, 1, f) != 1 || fread(&aw, 8, 1, f) != 1 || fread(&n, 8, 1, f) != 1) return -1;
    fseek(f, (long)(n * 4 + n * 8 + n * 8), SEEK_CUR); double s = 0, x; for (int c = 0; c < NC; c++) { if (fread(&x, 8, 1, f) != 1) return -1; s += x; } fclose(f);
    double want = 0; for (u64 i = 1; i <= it; i++) want += (double)(float)((double)i / 1000.0) * nv; return it ? fabs(s - want) / want : 0;
}
int main(int argc, char** argv) {
    int T = argc > 1 ? atoi(argv[1]) : 4; double secs = argc > 2 ? atof(argv[2]) : 4; double lim = argc > 3 ? atof(argv[3]) : 0; initEngine(); int bad = 0;
    string cj = "{\"players\":3,\"stack\":50,\"threads\":" + to_string(T) + ",\"maxSeconds\":" + to_string(secs) + (lim > 0 ? ",\"memLimitMB\":" + to_string(lim) : "") + "}";
    Solver S; S.cfg = configFromJson(parseJson(cj)); if (!S.prepare(2, {})) return 1; int N = S.N, nv = (52 - 5 - 2 * (N - 1)) * (52 - 5 - 2 * (N - 1) - 1) / 2;
    atomic<bool> done{false}; atomic<u64> reads{0}; double peakMB = 0;
    thread reader([&] { vector<float> sg(NC * MAXA), reach(NC); vector<double> E(NC * MAXA), En(NC); double sink = 0;
        while (!done) { for (int id = 0; id < (int)S.g.nodes.size() && !done; id++) { const PreNode& n = S.g.nodes[id]; if (n.type != T_DECIDE) continue; S.avgStrategy(id, sg.data()); S.ownReach(id, n.player, reach.data());
#ifdef BASE
                memcpy(E.data(), &S.evs[S.off[n.di]], sizeof(double) * NC * n.nA); memcpy(En.data(), &S.evn[(size_t)n.di * NC], sizeof(double) * NC);
#else
                S.nodeEv(id, E.data(), En.data());
#endif
                sink += sg[0] + reach[0] + E[0] + En[0] + (double)S.iters.load() + S.elapsed + (double)S.postBytes.load(); reads++; } }
        if (sink < 0) printf(" "); });
    int saves = 0; double worst = 0;
    S.run([&] { double g[MAXN]; S.deviationGain(g); string f = "stress_" + to_string(saves++) + ".sol"; S.save(f, cj, true); double gap = rootGap(f, nv); worst = max(worst, gap); remove(f.c_str()); peakMB = max(peakMB, S.postBytes.load() / 1048576.0); });
    u64 first = S.iters.load();
    printf("first run: %llu deals, %d checkpoints written while solving, %llu result reads by the second thread\n", (unsigned long long)first, saves, (unsigned long long)reads.load());
    printf("1. checkpoint moment check: largest gap %.2e %s\n", worst, worst < 1e-5 ? "ok" : "BAD"); if (!(worst < 1e-5)) bad++;
    u64 nodes = 0, bytes = 0; for (auto& nd : S.g.nodes) if (nd.type == T_FLOP) walk(S, nd.root.load(), nodes, bytes);
    bool ok2 = nodes == S.postNodes.load() && bytes == S.postBytes.load() && (lim <= 0 || bytes <= lim * 1048576.0) && (lim <= 0 || peakMB <= lim);
    printf("2. stored postflop nodes %llu, counter %llu; stored bytes %llu, counter %llu%s %s\n", (unsigned long long)nodes, (unsigned long long)S.postNodes.load(), (unsigned long long)bytes, (unsigned long long)S.postBytes.load(), lim > 0 ? (", limit " + to_string((u64)(lim * 1048576)) + ", memFull " + (S.memFull.load() ? "yes" : "no")).c_str() : "", ok2 ? "ok" : "BAD"); if (!ok2) bad++;
    S.cfg.maxSeconds = S.elapsed + 1; S.run(nullptr); u64 second = S.iters.load(); done = true; reader.join();
    printf("3. continued after it ended by itself: %llu more deals %s\n", (unsigned long long)(second - first), second > first + 10 ? "ok" : "BAD"); if (!(second > first + 10)) bad++;
    printf(bad ? "FAILED\n" : "all ok\n"); return bad ? 1 : 0;
}
