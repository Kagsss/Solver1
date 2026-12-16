// Squid / stand-up side game: what winning this pot is worth to every seat.
//
// Rules covered (all set from the "squidGame" entry of the setup):
//   total   squids handed out in a round (vanilla: players - 1)
//   cap     most squids one seat can hold (vanilla: 1; 0 = no cap, the progressive game)
//   first   squids the first pot of the round is worth (normally 1)
//   rising  0: every squid is worth `value`.  1: a stack of k squids is worth 1+2+...+k times `value`
//   value   bb paid per squid
//   have    squids each seat holds now, in seat order (first seat to act preflop ... big blind)
//   chop    0: a split pot gives nobody a squid (default).  1: the winners share it
// One squid goes to the winner of each pot, unless the winner is at the cap. The round ends when `total`
// squids are out. Every seat with no squid then pays every seat with squids `value` times the worth of
// that seat's stack. With total = players - 1 and cap = 1 this is the plain stand-up game: one seat is
// left without, and it pays `value` to everybody else.
//
// The table assumes each later pot is equally likely to go to any seat that can still take a squid
// (the same idea as ICM in tournaments, and the same assumption the perceived-ante calculators make).
// The solver then adds, for the pot being played, the change in every seat's expected final payment.
#pragma once
#include <vector>
#include <map>
#include <numeric>
#include <algorithm>

struct SquidRules { int N = 6, total = 5, cap = 1, first = 1; bool rising = false; double X = 0; };

struct SquidTable {
    SquidRules R; std::map<std::vector<int>, std::vector<double>> memo;
    explicit SquidTable(const SquidRules& r) : R(r) {
        if (R.cap <= 0 || R.cap > R.total) R.cap = std::max(1, R.total);
        R.total = std::max(0, std::min(R.total, R.N * R.cap)); R.first = std::max(1, R.first); }
    double worth(int k) const { return R.rising ? k * (k + 1) / 2.0 : (double)k; }
    // squids seat w would be handed for winning the next pot
    int award(const std::vector<int>& k, int w) const {
        int handed = std::accumulate(k.begin(), k.end(), 0), left = R.total - handed; if (left <= 0 || k[w] >= R.cap) return 0;
        return std::min(std::min(handed == 0 ? R.first : 1, left), R.cap - k[w]); }
    bool over(const std::vector<int>& k) const { for (size_t w = 0; w < k.size(); w++) if (award(k, (int)w) > 0) return false; return true; }
    // expected final payment of every seat; s must be sorted from most squids to fewest
    const std::vector<double>& sorted(const std::vector<int>& s) {
        auto it = memo.find(s); if (it != memo.end()) return it->second;
        int N = (int)s.size(); std::vector<double> v(N, 0.0); std::vector<int> el; for (int w = 0; w < N; w++) if (award(s, w) > 0) el.push_back(w);
        if (el.empty()) { int zeros = 0; double pool = 0; for (int j = 0; j < N; j++) { if (s[j] == 0) zeros++; else pool += worth(s[j]); }
            for (int i = 0; i < N; i++) v[i] = s[i] == 0 ? -R.X * pool : R.X * worth(s[i]) * zeros; }
        else for (int w : el) { std::vector<int> t = s; t[w] += award(s, w); std::vector<int> idx(N); std::iota(idx.begin(), idx.end(), 0);
            std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) { return t[a] > t[b]; }); std::vector<int> ts(N); for (int i = 0; i < N; i++) ts[i] = t[idx[i]];
            const std::vector<double>& u = sorted(ts); for (int i = 0; i < N; i++) v[idx[i]] += u[i] / el.size(); }
        return memo[s] = v; }
    void values(const std::vector<int>& k, std::vector<double>& V) {
        int N = (int)k.size(); std::vector<int> idx(N); std::iota(idx.begin(), idx.end(), 0); std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) { return k[a] > k[b]; });
        std::vector<int> ks(N); for (int i = 0; i < N; i++) ks[i] = k[idx[i]]; const std::vector<double>& u = sorted(ks); V.assign(N, 0.0); for (int i = 0; i < N; i++) V[idx[i]] = u[i]; }
    // d[w][i]: change in seat i's expected final payment when seat w wins this pot (all zero when w gets no squid)
    void deltas(const std::vector<int>& k, std::vector<std::vector<double>>& d) {
        int N = (int)k.size(); std::vector<double> V0, V1; values(k, V0); d.assign(N, std::vector<double>(N, 0.0));
        for (int w = 0; w < N; w++) { int a = award(k, w); if (a <= 0) continue; std::vector<int> t = k; t[w] += a; values(t, V1); for (int i = 0; i < N; i++) d[w][i] = V1[i] - V0[i]; } }
};
