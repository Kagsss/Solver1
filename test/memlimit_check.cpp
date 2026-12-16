// Memory limit check with one worker and a fixed seed: for a range of limits, what the counters say must equal what
// is really stored, and the limit must hold. A node made under a parent that could not be stored shows up here as
// "counter > stored" (it is counted, but nothing owns it). usage: memlimit_check   (original engine: -DHEADER=...)
#ifndef HEADER
#define HEADER "../src/engine.h"
#endif
#include HEADER
static void walk(const Solver& S, PNode* n, u64& nodes, u64& bytes) { if (!n) return; int nb = n->street == 1 ? S.nbF : n->street == 2 ? S.nbT : S.nbR; nodes++; bytes += sizeof(PNode) + sizeof(float) * nb * n->nA; for (int a = 0; a < n->nA; a++) walk(S, n->ch[a].load(), nodes, bytes); }
int main() {
    initEngine(); int bad = 0, tried = 0; u64 lost = 0;
    for (int k = 0; k < 40; k++) { double lim = 0.02 + 0.0137 * k; tried++;
        string cj = "{\"players\":3,\"stack\":50,\"memLimitMB\":" + to_string(lim) + "}"; Solver S; S.cfg = configFromJson(parseJson(cj)); if (!S.prepare(2, {})) return 1;
        unique_ptr<Solver::Ctx> cx(new Solver::Ctx); unique_ptr<Deal> d(new Deal); cx->rng.seed(7 + k); cx->ar.buf.resize(1 << 20);
        for (int i = 1; i <= 3000; i++) { S.iteration(*cx, *d, i / 1000.f, true); S.iters = i; }
        u64 nodes = 0, bytes = 0; for (auto& nd : S.g.nodes) if (nd.type == T_FLOP) walk(S, nd.root.load(), nodes, bytes);
        bool ok = nodes == S.postNodes.load() && bytes == S.postBytes.load() && (double)S.postBytes.load() <= lim * 1048576.0;
        if (!ok) { bad++; lost += S.postNodes.load() - nodes; if (bad <= 3) printf("  limit %.4f MB: stored %llu nodes / %llu bytes, counters %llu / %llu\n", lim, (unsigned long long)nodes, (unsigned long long)bytes, (unsigned long long)S.postNodes.load(), (unsigned long long)S.postBytes.load()); } }
    printf("memory limit check: %d limits tried, %d with counters that do not match what is stored (%llu nodes without an owner)\n", tried, bad, (unsigned long long)lost); return bad ? 1 : 0;
}
