// One worker, fixed seed, no clock: writes a complete checkpoint per setup. Two engine versions that do the same
// arithmetic give byte-identical files. usage: determinism <output prefix> [deals, default 5000]
// build against another engine with -DHEADER='"path/engine.h"'
#ifndef HEADER
#define HEADER "../src/engine.h"
#endif
#include HEADER
static const char* CONFIGS[] = {
    "{\"players\":2,\"stack\":10,\"pushFold\":1,\"rakePct\":0}",
    "{\"players\":3,\"stacks\":[15,8,12],\"pushFold\":1,\"anteType\":2,\"ante\":1,\"rakePct\":0}",
    "{\"players\":3,\"stacks\":[15,8,12],\"pushFold\":1,\"anteType\":2,\"ante\":1,\"rakePct\":0,\"squid\":{\"value\":3,\"have\":[0,1,0]}}",
    "{\"players\":2,\"stack\":100,\"limpMode\":1,\"rakePct\":0}",
    "{\"players\":3,\"stack\":50}",
    "{\"players\":6,\"stack\":100,\"limpMode\":0,\"coldCallMask\":8,\"rakePct\":5,\"rakeCap\":0.6,\"flopTurnGroups\":12,\"riverGroups\":20,\"strongSplit\":3}",
    "{\"players\":4,\"stacks\":[23,100,7.5,41],\"anteType\":3,\"ante\":1,\"limpMode\":2}",
    // squid / stand-up games the way the app sets them up: everyone may limp, 2x open, all-in at any depth
    "{\"players\":4,\"stack\":100,\"limpMode\":2,\"openSize\":2,\"jamBelow\":100000,\"maxCallers\":3,\"squidGame\":{\"value\":5,\"have\":[0,1,0,0]}}",
    "{\"players\":4,\"stack\":60,\"limpMode\":2,\"openSize\":2,\"jamBelow\":100000,\"maxCallers\":3,\"squidGame\":{\"value\":4,\"have\":[0,2,0,1],\"total\":6,\"cap\":0,\"first\":1,\"rising\":1}}",
    "{\"players\":3,\"stacks\":[15,8,12],\"pushFold\":1,\"anteType\":2,\"ante\":1,\"rakePct\":0,\"squidGame\":{\"value\":3,\"have\":[0,1,0],\"chop\":1}}",
};
int main(int argc, char** argv) {
    if (argc < 2) return 9; int deals = argc > 2 ? atoi(argv[2]) : 5000; initEngine();
    for (int c = 0; c < (int)(sizeof CONFIGS / sizeof *CONFIGS); c++) {
        Solver s; s.cfg = configFromJson(parseJson(CONFIGS[c])); if (!s.prepare(2, {})) return 1;
        unique_ptr<Solver::Ctx> cx(new Solver::Ctx); unique_ptr<Deal> d(new Deal); cx->rng.seed(123); cx->ar.buf.resize(1 << 20);
        for (int i = 1; i <= deals; i++) { s.iteration(*cx, *d, i / 1000.f, true); s.iters = i; if (i % 1000 == 0) s.avgPass(i / 1000.f); }
        if (!s.save(string(argv[1]) + to_string(c) + ".sol", CONFIGS[c], true)) return 2;
        printf("setup %d: %d deals, %llu postflop nodes\n", c, deals, (unsigned long long)s.postNodes.load());
    }
}
