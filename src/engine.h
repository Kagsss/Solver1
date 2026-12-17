// Multiway preflop solver engine.
// Method: external-sampling Monte Carlo CFR. Each iteration deals one board and one hand to every player; then,
// for each player in turn ("the traverser"), every action of that player is explored for ALL of his possible hands
// at once, while the other players act once each by sampling from their current strategy.
// Preflop a hand is one of the 169 classes. Postflop hands are grouped into buckets by strength (and spread on
// flop and turn); the postflop betting tree behind every preflop line is created the first time play reaches it.
#pragma once
#include <mutex>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <array>
#include <algorithm>
#include <atomic>
#include <thread>
#include <mutex>
#include <chrono>
#include <memory>
#include <functional>
using namespace std;
typedef uint32_t u32; typedef uint64_t u64; typedef uint16_t u16; typedef uint8_t u8;

#define MAXN 9
#define MAXA 6
static const int NH = 1326, NC = 169;

// ================================================================ small JSON reader
struct JV {
    enum T { NUL, NUM, STR, ARR, OBJ, BOOL } t = NUL; double n = 0; string s; vector<JV> a; vector<pair<string, JV>> o;
    const JV* get(const string& k) const { for (auto& kv : o) if (kv.first == k) return &kv.second; return nullptr; }
    double num(const string& k, double d) const { const JV* v = get(k); return v && (v->t == NUM || v->t == BOOL) ? v->n : d; }
    string str(const string& k, const string& d) const { const JV* v = get(k); return v && v->t == STR ? v->s : d; }
    vector<float> arr(const string& k, vector<float> d) const { const JV* v = get(k); if (!v || v->t != ARR) return d; vector<float> r; for (auto& x : v->a) r.push_back((float)x.n); return r; }
};
struct JP {
    const char* p; const char* e; bool ok = true;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    JV val() {
        ws(); JV v; if (p >= e) { ok = false; return v; }
        if (*p == '{') { p++; v.t = JV::OBJ; ws(); if (p < e && *p == '}') { p++; return v; }
            for (;;) { ws(); JV k = val(); ws(); if (p >= e || *p != ':') { ok = false; return v; } p++; JV x = val(); v.o.push_back({k.s, x}); ws(); if (p < e && *p == ',') { p++; continue; } if (p < e && *p == '}') { p++; return v; } ok = false; return v; } }
        if (*p == '[') { p++; v.t = JV::ARR; ws(); if (p < e && *p == ']') { p++; return v; }
            for (;;) { v.a.push_back(val()); ws(); if (p < e && *p == ',') { p++; continue; } if (p < e && *p == ']') { p++; return v; } ok = false; return v; } }
        if (*p == '"') { p++; v.t = JV::STR; while (p < e && *p != '"') { if (*p == '\\' && p + 1 < e) { p++; char c = *p; v.s += c == 'n' ? '\n' : c == 't' ? '\t' : c; } else v.s += *p; p++; } if (p < e) p++; return v; }
        if (!strncmp(p, "true", 4)) { p += 4; v.t = JV::BOOL; v.n = 1; return v; }
        if (!strncmp(p, "false", 5)) { p += 5; v.t = JV::BOOL; v.n = 0; return v; }
        if (!strncmp(p, "null", 4)) { p += 4; return v; }
        char* q; v.n = strtod(p, &q); if (q == p) { ok = false; p++; return v; } p = q; v.t = JV::NUM; return v;
    }
};
static JV parseJson(const string& s, bool* ok = nullptr) { JP jp{s.data(), s.data() + s.size()}; JV v = jp.val(); if (ok) *ok = jp.ok; return v; }
static string jesc(const string& s) { string o; for (char c : s) { if (c == '"' || c == '\\') o += '\\'; if (c == '\n') { o += "\\n"; continue; } o += c; } return o; }

// ================================================================ cards
static int H1[NH], H2[NH], HIDX[52][52], HCLS[NH], CLS_COMBOS[NC];
static inline int msb(u32 x) { return 31 - __builtin_clz(x); }
static string className(int c) { static const char* R = "23456789TJQKA"; int a = c / 13, b = c % 13; string s; if (a == b) { s += R[a]; s += R[a]; } else if (a > b) { s += R[a]; s += R[b]; s += 's'; } else { s += R[b]; s += R[a]; s += 'o'; } return s; }
static u32 FLUSHV[8192]; static u8 STRT[8192];
static void initCards() {
    int k = 0;
    for (int a = 0; a < 52; a++) for (int b = a + 1; b < 52; b++) {
        H1[k] = a; H2[k] = b; HIDX[a][b] = HIDX[b][a] = k;
        int ra = a >> 2, rb = b >> 2, hi = max(ra, rb), lo = min(ra, rb);
        HCLS[k] = hi == lo ? hi * 13 + hi : ((a & 3) == (b & 3) ? hi * 13 + lo : lo * 13 + hi); k++;
    }
    memset(CLS_COMBOS, 0, sizeof CLS_COMBOS); for (int h = 0; h < NH; h++) CLS_COMBOS[HCLS[h]]++;
    for (int m = 0; m < 8192; m++) {
        int top = 0; for (int r = 12; r >= 4; r--) if (((m >> (r - 4)) & 31) == 31) { top = r + 1; break; }
        if (!top && (m & 0x100F) == 0x100F) top = 3 + 1;   // wheel: A2345, five high
        STRT[m] = (u8)top;
        if (__builtin_popcount(m) >= 5) { if (top) FLUSHV[m] = (8u << 26) | (u32)(top - 1); else { int mm = m; while (__builtin_popcount(mm) > 5) mm &= mm - 1; FLUSHV[m] = (5u << 26) | (u32)mm; } }
        else FLUSHV[m] = 0;
    }
}
static inline u32 finishEval(int um, int q, int t, int p) {
    if (q) { int qr = msb(q); int k = msb(um & ~(1 << qr)); return (7u << 26) | (qr << 4) | k; }
    if (t) { int tr = msb(t); int rest = (t & ~(1 << tr)) | p; if (rest) return (6u << 26) | (tr << 4) | msb(rest); }
    if (STRT[um]) return (4u << 26) | (u32)(STRT[um] - 1);
    if (t) { int tr = msb(t); int k = um & ~(1 << tr); while (__builtin_popcount(k) > 2) k &= k - 1; return (3u << 26) | (tr << 13) | k; }
    if (p) { int hi = msb(p), p2 = p & ~(1 << hi);
        if (p2) { int lo = msb(p2); int k = msb(um & ~(1 << hi) & ~(1 << lo)); return (2u << 26) | (hi << 8) | (lo << 4) | k; }
        int k = um & ~(1 << hi); while (__builtin_popcount(k) > 3) k &= k - 1; return (1u << 26) | (hi << 13) | k; }
    int k = um; while (__builtin_popcount(k) > 5) k &= k - 1; return (u32)k;
}
// strength of the best five of the given cards (5 to 7 cards); higher is better
static inline u32 evalCards(const int* c, int n) {
    int sm[4] = {0, 0, 0, 0}; u8 cnt[13] = {0};
    for (int i = 0; i < n; i++) { int r = c[i] >> 2; sm[c[i] & 3] |= 1 << r; cnt[r]++; }
    for (int s = 0; s < 4; s++) if (__builtin_popcount(sm[s]) >= 5) return FLUSHV[sm[s]];
    int um = sm[0] | sm[1] | sm[2] | sm[3], q = 0, t = 0, p = 0;
    for (int r = 0; r < 13; r++) { if (cnt[r] == 4) q |= 1 << r; else if (cnt[r] == 3) t |= 1 << r; else if (cnt[r] == 2) p |= 1 << r; }
    return finishEval(um, q, t, p);
}
// The board half of a 7-card evaluation, computed once and reused for every hole-card pair.
struct BoardEval {
    int sm[4] = {0, 0, 0, 0}; u8 cnt[13] = {0}; int um = 0, q = 0, t = 0, p = 0, flushSuit = -1;
    explicit BoardEval(const int* board) {
        for (int i = 0; i < 5; i++) { int r = board[i] >> 2; sm[board[i] & 3] |= 1 << r; cnt[r]++; um |= 1 << r; }
        for (int s = 0; s < 4; s++) if (__builtin_popcount(sm[s]) == 5) flushSuit = s;
        for (int r = 0; r < 13; r++) { if (cnt[r] == 4) q |= 1 << r; else if (cnt[r] == 3) t |= 1 << r; else if (cnt[r] == 2) p |= 1 << r; }
    }
};
static inline u32 evalBoardPlus(const BoardEval& B, int a, int b) {
    if (B.flushSuit >= 0) {
        int mask = B.sm[B.flushSuit];
        if ((a & 3) == B.flushSuit) mask |= 1 << (a >> 2);
        if ((b & 3) == B.flushSuit) mask |= 1 << (b >> 2);
        return FLUSHV[mask];
    }
    int sa = a & 3, sb = b & 3, ra = a >> 2, rb = b >> 2;
    int maskA = B.sm[sa] | (1 << ra); if (sb == sa) maskA |= 1 << rb;
    if (__builtin_popcount(maskA) >= 5) return FLUSHV[maskA];
    if (sb != sa) { int maskB = B.sm[sb] | (1 << rb); if (__builtin_popcount(maskB) >= 5) return FLUSHV[maskB]; }

    int q = B.q, t = B.t, p = B.p;
    auto updateRank = [&](int r, int add) {
        int old = B.cnt[r], now = old + add, bit = 1 << r;
        if (old == 2) p &= ~bit; else if (old == 3) t &= ~bit; else if (old == 4) q &= ~bit;
        if (now == 2) p |= bit; else if (now == 3) t |= bit; else if (now == 4) q |= bit;
    };
    if (ra == rb) updateRank(ra, 2); else { updateRank(ra, 1); updateRank(rb, 1); }
    return finishEval(B.um | (1 << ra) | (1 << rb), q, t, p);
}

struct Rng { u64 s[4];
    static u64 sm(u64& x) { u64 z = (x += 0x9E3779B97F4A7C15ULL); z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL; z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL; return z ^ (z >> 31); }
    void seed(u64 x) { for (int i = 0; i < 4; i++) s[i] = sm(x); }
    inline u64 next() { u64 r = ((s[1] * 5) << 7 | (s[1] * 5) >> 57) * 9, t = s[1] << 17; s[2] ^= s[0]; s[3] ^= s[1]; s[1] ^= s[2]; s[0] ^= s[3]; s[2] ^= t; s[3] = (s[3] << 45) | (s[3] >> 19); return r; }
    inline u32 below(u32 n) { return (u32)(((next() >> 32) * (u64)n) >> 32); }
    inline float unit() { return (float)((next() >> 40) * (1.0 / 16777216.0)); }
};

// A fixed "strong range": big pairs, big suited cards and the best offsuit hands. Strength against this range
// separates hands that beat a random hand equally often but fare very differently against good hands (kickers).
static float WSTR[NH];
static void initStrong() {
    for (int h = 0; h < NH; h++) { int a = H1[h] >> 2, b = H2[h] >> 2, hi = max(a, b), lo = min(a, b); bool su = (H1[h] & 3) == (H2[h] & 3); bool in;
        if (hi == lo) in = hi >= 5;                                   // 77+
        else if (su) in = (hi == 12 && lo >= 7) || (hi == 11 && lo >= 8) || (hi == 10 && lo >= 8) || (hi == 9 && lo == 8) || (hi == 8 && lo == 7);   // A9s+ KTs+ QTs+ JTs T9s
        else in = (hi == 12 && lo >= 9) || (hi == 11 && lo == 10);   // AJo+ KQo
        WSTR[h] = in ? 1.0f : 0.0f; }
}
// ================================================================ hand strength on a finished board
// hs[h] = chance that hand h beats one random other hand on this 5-card board (ties count half); rk[h] = strength.
// Hands that use a board card get rk = 0 and hs = -1.
static void riverStrength(const int* board, u32* rk, float* hs, float* hs2 = nullptr, int* validHands = nullptr, int* validCount = nullptr) {
    bool used[52] = {false}; for (int i = 0; i < 5; i++) used[board[i]] = true;
    memset(rk, 0, sizeof(u32) * NH);
    if (hs) for (int h = 0; h < NH; h++) hs[h] = -1;
    if (hs2) for (int h = 0; h < NH; h++) hs2[h] = -1;

    int rest[47], nr = 0;
    for (int c = 0; c < 52; c++) if (!used[c]) rest[nr++] = c;

    // Hands that make no flush are ranked by their two ranks alone, so each of the 91 rank pairs is evaluated
    // once per board and shared. Flush hands are evaluated one by one. Only the distinct values are sorted;
    // the hands are then placed in strength order with one counting pass. Every count below is a whole number
    // (the strong-range weights are 0 or 1), so the order of hands inside a group of equal strength does not
    // change any result.
    u32 ev[1081]; u16 ent[1081], hh[1081]; int n = 0, ne = 0;
    short nfEnt[169]; memset(nfEnt, -1, sizeof nfEnt);
    float totW = 0, cardW[52] = {0};
    BoardEval boardEval(board);
    int suitCnt[4] = {0, 0, 0, 0}; for (int i = 0; i < 5; i++) suitCnt[board[i] & 3]++;
    const bool boardFlush = boardEval.flushSuit >= 0;
    for (int i = 0; i < nr; i++) for (int j = i + 1; j < nr; j++) {
        int a = rest[i], b = rest[j], h = HIDX[a][b], sa = a & 3, sb = b & 3; u32 r; int e;
        if (boardFlush || suitCnt[sa] + 1 + (sb == sa) >= 5 || suitCnt[sb] >= 4) { r = evalBoardPlus(boardEval, a, b); e = ne; ev[ne++] = r; }
        else { int key = (a >> 2) * 13 + (b >> 2); e = nfEnt[key]; if (e < 0) { e = ne; nfEnt[key] = (short)e; ev[ne++] = evalBoardPlus(boardEval, a, b); } r = ev[e]; }
        rk[h] = r; ent[n] = (u16)e; hh[n] = (u16)h; n++;
        if (validHands) validHands[n - 1] = h;
        if (hs2) { float w = WSTR[h]; if (w > 0) { totW += w; cardW[a] += w; cardW[b] += w; } }
    }
    if (validCount) *validCount = n;
    if (!hs) return;

    // distinct values in rising order -> a group number for every entry
    u64 sv[1081]; for (int e = 0; e < ne; e++) sv[e] = ((u64)ev[e] << 16) | (u32)e;
    if (ne <= 256) { for (int i = 1; i < ne; i++) { u64 x = sv[i]; int k = i - 1; while (k >= 0 && sv[k] > x) { sv[k + 1] = sv[k]; k--; } sv[k + 1] = x; } }
    else sort(sv, sv + ne);
    u16 grp[1081]; int ng = 0;
    for (int i = 0; i < ne; i++) { if (i > 0 && (sv[i] >> 16) != (sv[i - 1] >> 16)) ng++; grp[sv[i] & 65535] = (u16)ng; }
    ng++;
    int start[1082]; memset(start, 0, sizeof(int) * (ng + 1));
    for (int i = 0; i < n; i++) start[grp[ent[i]] + 1]++;
    for (int g = 0; g < ng; g++) start[g + 1] += start[g];
    u16 sh[1081]; { int at[1081]; memcpy(at, start, sizeof(int) * ng); for (int i = 0; i < n; i++) sh[at[grp[ent[i]]]++] = hh[i]; }

    // One pass over equal-rank groups computes both random-range and strong-range strength.
    // Only cards touched by the current group are reset afterwards.
    int below = 0, cb[52] = {0}, gc[52] = {0};
    float bw = 0, cbw[52] = {0}, gcw[52] = {0};
    const float denom = 990.0f;   // C(45,2) other hands
    u8 ga[1081], gb[1081]; float gwgt[1081];
    for (int gi = 0; gi < ng; gi++) {
        const int i = start[gi], j = start[gi + 1]; int touched[104], nt = 0; float gw = 0;
        for (int k = i; k < j; k++) {
            int h = sh[k], a = H1[h], b = H2[h];
            ga[k] = (u8)a; gb[k] = (u8)b;
            if (!gc[a]) touched[nt++] = a;
            gc[a]++;
            if (!gc[b]) touched[nt++] = b;
            gc[b]++;
            float w = hs2 ? WSTR[h] : 0; gwgt[k] = w;
            if (w > 0) { gw += w; gcw[a] += w; gcw[b] += w; }
        }
        int g = j - i;
        for (int k = i; k < j; k++) {
            int h = sh[k], a = ga[k], b = gb[k];
            hs[h] = ((float)(below - cb[a] - cb[b]) + 0.5f * (float)(g - gc[a] - gc[b] + 1)) / denom;
            if (hs2) { float ws = gwgt[k], den = totW - cardW[a] - cardW[b] + ws;
                hs2[h] = den > 0.5f ? ((bw - cbw[a] - cbw[b]) + 0.5f * (gw - gcw[a] - gcw[b] + ws)) / den : hs[h]; }
        }
        for (int k = i; k < j; k++) {
            int a = ga[k], b = gb[k]; float w = gwgt[k];
            cb[a]++; cb[b]++;
            if (w > 0) { cbw[a] += w; cbw[b] += w; }
        }
        for (int k = 0; k < nt; k++) { gc[touched[k]] = 0; gcw[touched[k]] = 0; }
        below += g; bw += gw;
    }
}

// ================================================================ suit patterns: one stored board per pattern
static int PERM[24][4], PCARD[24][52]; static u16 PHAND[24][NH];
static unordered_map<u32, int> FLOPIDX, TURNIDX; static vector<u32> FLOPKEY, TURNKEY;
// Direct exact-board -> canonical-board lookups, indexed by colex combination number.
// This keeps hash maps and the 24-permutation canonicalisation out of solve iterations.
struct BoardLookup { u16 idx; u8 perm; };
static BoardLookup FLOP_LOOKUP[22100], TURN_LOOKUP[270725];
static inline int choose2(int n) { return n < 2 ? 0 : n * (n - 1) / 2; }
static inline int choose3(int n) { return n < 3 ? 0 : n * (n - 1) * (n - 2) / 6; }
static inline int choose4(int n) { return n < 4 ? 0 : n * (n - 1) * (n - 2) * (n - 3) / 24; }
static inline int flopLookupIndex(int a, int b, int c) { return choose3(c) + choose2(b) + a; }          // a < b < c
static inline int turnLookupIndex(int a, int b, int c, int d) { return choose4(d) + choose3(c) + choose2(b) + a; }  // a < b < c < d
static inline u32 canonKey(const int* c, int n, int* bestPerm) {
    u32 best = 0xFFFFFFFFu; int bp = 0;
    for (int p = 0; p < 24; p++) { int m[4]; for (int i = 0; i < n; i++) m[i] = PCARD[p][c[i]];
        for (int i = 1; i < n; i++) { int x = m[i], j = i; while (j > 0 && m[j - 1] > x) { m[j] = m[j - 1]; j--; } m[j] = x; }
        u32 k = 0; for (int i = 0; i < n; i++) k = k << 6 | (u32)m[i];
        if (k < best) { best = k; bp = p; } }
    if (bestPerm) *bestPerm = bp; return best;
}
static void initPerms() {
    int a[4] = {0, 1, 2, 3}, k = 0; do { for (int i = 0; i < 4; i++) PERM[k][i] = a[i]; k++; } while (next_permutation(a, a + 4));
    for (int p = 0; p < 24; p++) { for (int c = 0; c < 52; c++) PCARD[p][c] = (c & ~3) | PERM[p][c & 3]; for (int h = 0; h < NH; h++) PHAND[p][h] = (u16)HIDX[PCARD[p][H1[h]]][PCARD[p][H2[h]]]; }
    int c[4];
    for (c[0] = 0; c[0] < 52; c[0]++) for (c[1] = c[0] + 1; c[1] < 52; c[1]++) for (c[2] = c[1] + 1; c[2] < 52; c[2]++) {
        int perm; u32 key = canonKey(c, 3, &perm); if (!FLOPIDX.count(key)) { FLOPIDX[key] = (int)FLOPKEY.size(); FLOPKEY.push_back(key); }
        FLOP_LOOKUP[flopLookupIndex(c[0], c[1], c[2])] = {(u16)FLOPIDX[key], (u8)perm};
        for (c[3] = c[2] + 1; c[3] < 52; c[3]++) {
            u32 k4 = canonKey(c, 4, &perm); if (!TURNIDX.count(k4)) { TURNIDX[k4] = (int)TURNKEY.size(); TURNKEY.push_back(k4); }
            TURN_LOOKUP[turnLookupIndex(c[0], c[1], c[2], c[3])] = {(u16)TURNIDX[k4], (u8)perm};
        }
    }
}

// ================================================================ strength tables for flop and turn
// For every stored flop and turn, and every hand: the average final strength (E) and how much it swings (S, the
// standard deviation of the final strength). Stored as one byte each; 255 in E marks a hand that uses a board card.
static vector<u8> TURN_E, TURN_S, TURN_R, FLOP_E, FLOP_S, FLOP_R;
static void runParallel(int threads, int n, const function<void(int)>& f) {
    atomic<int> next{0}; vector<thread> th; auto work = [&] { for (;;) { int i = next.fetch_add(1); if (i >= n) break; f(i); } };
    for (int t = 1; t < threads; t++) th.emplace_back(work); work(); for (auto& t : th) t.join();
}
static void buildTables(int threads, const function<void(double)>& progress) {
    int nT = (int)TURNKEY.size(), nF = (int)FLOPKEY.size();
    TURN_E.assign((size_t)nT * NH, 255); TURN_S.assign((size_t)nT * NH, 0); TURN_R.assign((size_t)nT * NH, 0); FLOP_E.assign((size_t)nF * NH, 255); FLOP_S.assign((size_t)nF * NH, 0); FLOP_R.assign((size_t)nF * NH, 0);
    atomic<int> done{0};
    runParallel(threads, nT, [&](int ti) {
        u32 key = TURNKEY[ti]; int b[5]; for (int i = 0; i < 4; i++) b[i] = (key >> (6 * (3 - i))) & 63;
        vector<float> hs(NH), hs2(NH), se(NH, 0), se2(NH, 0), sr(NH, 0); vector<u32> rk(NH); vector<int> n(NH, 0);
        for (int r = 0; r < 52; r++) { if (r == b[0] || r == b[1] || r == b[2] || r == b[3]) continue; b[4] = r; riverStrength(b, rk.data(), hs.data(), hs2.data());
            for (int h = 0; h < NH; h++) if (hs[h] >= 0) { se[h] += hs[h]; se2[h] += hs[h] * hs[h]; sr[h] += hs2[h]; n[h]++; } }
        for (int h = 0; h < NH; h++) if (n[h]) { float e = se[h] / n[h], var = max(0.f, se2[h] / n[h] - e * e);
            TURN_E[(size_t)ti * NH + h] = (u8)min(254.f, e * 254.f + 0.5f); TURN_S[(size_t)ti * NH + h] = (u8)min(255.f, sqrtf(var) * 510.f + 0.5f); TURN_R[(size_t)ti * NH + h] = (u8)min(255.f, sr[h] / n[h] * 255.f + 0.5f); }
        int d = ++done; if (progress && d % 256 == 0) progress(0.95 * d / nT);
    });
    runParallel(threads, nF, [&](int fi) {
        u32 key = FLOPKEY[fi]; int b[4]; for (int i = 0; i < 3; i++) b[i] = (key >> (6 * (2 - i))) & 63;
        vector<float> se(NH, 0), se2(NH, 0), sr(NH, 0); vector<int> n(NH, 0);
        for (int t = 0; t < 52; t++) { if (t == b[0] || t == b[1] || t == b[2]) continue; b[3] = t; int perm; u32 k4 = canonKey(b, 4, &perm); int ti = TURNIDX[k4];
            for (int h = 0; h < NH; h++) { if (H1[h] == t || H2[h] == t || H1[h] == b[0] || H1[h] == b[1] || H1[h] == b[2] || H2[h] == b[0] || H2[h] == b[1] || H2[h] == b[2]) continue;
                size_t at = (size_t)ti * NH + PHAND[perm][h]; float e = TURN_E[at] / 254.f, s = TURN_S[at] / 510.f; se[h] += e; se2[h] += s * s + e * e; sr[h] += TURN_R[at]; n[h]++; } }
        for (int h = 0; h < NH; h++) if (n[h]) { float e = se[h] / n[h], var = max(0.f, se2[h] / n[h] - e * e);
            FLOP_E[(size_t)fi * NH + h] = (u8)min(254.f, e * 254.f + 0.5f); FLOP_S[(size_t)fi * NH + h] = (u8)min(255.f, sqrtf(var) * 510.f + 0.5f); FLOP_R[(size_t)fi * NH + h] = (u8)min(255.f, sr[h] / n[h] + 0.5f); }
    });
    if (progress) progress(1.0);
}
static bool loadTables(const string& path) {
    FILE* f = fopen(path.c_str(), "rb"); if (!f) return false; u32 hd[4]; size_t nT = TURNKEY.size() * NH, nF = FLOPKEY.size() * NH; bool ok = fread(hd, 4, 4, f) == 4 && hd[0] == 0x50465442 && hd[1] == 3 && hd[2] == nT && hd[3] == nF;
    if (ok) { TURN_E.resize(nT); TURN_S.resize(nT); TURN_R.resize(nT); FLOP_E.resize(nF); FLOP_S.resize(nF); FLOP_R.resize(nF); ok = fread(TURN_E.data(), 1, nT, f) == nT && fread(TURN_S.data(), 1, nT, f) == nT && fread(TURN_R.data(), 1, nT, f) == nT && fread(FLOP_E.data(), 1, nF, f) == nF && fread(FLOP_S.data(), 1, nF, f) == nF && fread(FLOP_R.data(), 1, nF, f) == nF; }
    if (!ok) { TURN_E.clear(); FLOP_E.clear(); }
    fclose(f); return ok;
}
static void saveTables(const string& path) {
    FILE* f = fopen(path.c_str(), "wb"); if (!f) return; u32 hd[4] = {0x50465442, 3, (u32)TURN_E.size(), (u32)FLOP_E.size()}; fwrite(hd, 4, 4, f);
    fwrite(TURN_E.data(), 1, TURN_E.size(), f); fwrite(TURN_S.data(), 1, TURN_S.size(), f); fwrite(TURN_R.data(), 1, TURN_R.size(), f); fwrite(FLOP_E.data(), 1, FLOP_E.size(), f); fwrite(FLOP_S.data(), 1, FLOP_S.size(), f); fwrite(FLOP_R.data(), 1, FLOP_R.size(), f); fclose(f);
}

// ================================================================ game setup
enum { A_FOLD = 0, A_CHECK = 1, A_CALL = 2, A_RAISE = 3, A_ALLIN = 4 };
struct Config {
    int N = 6; float sb = 0.5f, bb = 1.0f; float stack[MAXN];
    int anteType = 0;          // 0 none, 1 every player pays `ante`, 2 big blind pays `ante` for the table, 3 button pays `ante`
    float ante = 0; bool straddle = false; float straddleSize = 2.0f;
    float rakePct = 0.05f, rakeCap = 0.6f; bool noFlopNoDrop = true;
    float openSize = 2.5f, sbOpen = 3.0f, isoPerLimper = 1.0f, bbIso = 3.5f;
    float tbIP = 3.4f, tbOOP = 4.4f, tbBvB = 3.0f, sqzPerCaller = 1.0f;
    float fbIP = 2.2f, fbOOP = 2.5f, fbCold = 2.35f;
    int maxRaises = 4; float allinFrac = 0.45f; float jamBelow = 0, rejamBelow = 0; bool pushFold = false;   // all-in also offered with up to jamBelow bb (rejamBelow for 3-bets and later, 0 = the same)
    int limpMode = 1;          // 0 no open-limps, 1 small blind only, 2 everyone
    bool bonusSplit = true;    // a split pot shares the winner-dependent bonus (false: a split pot pays no bonus, the squid stays in the middle)
    int maxCallers = 9;        // how many seats may call the same raise (the big blind may always call)
    int coldCallMask = 0x1FF;  // which seats may call a raise they have not put money in against (bit per seat)
    // postflop model
    int nE = 12, nR = 20; bool spread = true; int rel = 1;   // rel: extra split of every group by strength against the strong range (1 = off)
    vector<float> bet2{0.66f}, raise2{0.75f}; int cap2 = 2;
    vector<float> bet3{0.66f}, raise3{0.75f}; int cap3 = 1;
    vector<float> bet4{0.66f}, raise4{}; int cap4 = 0;
    float allinThr = 0.67f, jamSPR = 1.2f;
    // side payments that depend on who wins the pot (squid, stand-up, bounties): bonus[w][i] is paid to seat i when seat w wins
    bool hasBonus = false; float bonus[MAXN][MAXN];
    // tournament prize money (ICM): a hand is worth the change in each seat's share of the prize pool, not the chips won.
    // payouts[k] is the prize for place k+1. The seats at this table are every player left in the tournament.
    bool icm = false; vector<float> payouts;
    // knockout bounties, on top of the prizes (same money units as the prizes). koHead[j]: the bounty on seat j's head.
    // koCash: the part of a head paid out to whoever busts it (1 = plain knockout or mystery bounty, 0.5 = progressive:
    // the rest moves onto the winner's own head). koPool: all bounty money still to be won, at this table or later.
    bool ko = false; float koHead[MAXN]; float koCash = 1; float koPool = 0;
    // looking one hand ahead (FGS): 1 = the chips a hand leaves are valued after one more hand is played, button moved on.
    // fgsDeals: hands dealt to solve, and again to value, each future table.
    int fgs = 0; double fgsDeals = 200000;
    // several raise sizes offered at once (empty = the single sizes above). Opens are x the big blind for every seat that
    // raises first in; 3-bets are x the raise, by position after the flop. All-in is offered too up to jamBelow.
    vector<float> openSizes, tbIPs, tbOOPs;
    bool checkDown = false;    // nobody bets after the flop: every hand that sees one goes to showdown
    int threads = 1; int flushEvery = 32; double maxSeconds = 0; double maxIters = 0; double memLimitMB = 4000; u64 seed = 1;
    Config() { for (int i = 0; i < MAXN; i++) { stack[i] = 100; koHead[i] = 0; } memset(bonus, 0, sizeof bonus); }
};
static vector<string> seatNames(int N, bool hu = true) {
    static const char* all[9] = {"UTG", "UTG1", "UTG2", "LJ", "HJ", "CO", "BTN", "SB", "BB"};
    vector<string> r; if (N == 2) return {"BTN", "BB"};
    if (N <= 6) { static const char* six[6] = {"UTG", "HJ", "CO", "BTN", "SB", "BB"}; for (int i = 6 - N; i < 6; i++) r.push_back(six[i]); if (N < 6 && N >= 3) { } return r; }
    for (int i = 9 - N; i < 9; i++) r.push_back(all[i]); r[0] = "UTG"; if (N >= 8) r[1] = "UTG1"; if (N == 9) r[2] = "UTG2"; return r;
}
#include "squid.h"
// "squidGame": the squid / stand-up side game, vanilla or progressive (rules in squid.h). Fills the bonus table.
static void squidFromJson(Config& c, const JV& j) {
    const JV* sq = j.get("squidGame"); if (!sq || sq->t != JV::OBJ) return; SquidRules R; R.N = c.N; R.X = sq->num("value", 0); if (R.X <= 0) return;
    R.total = (int)sq->num("total", c.N - 1); R.cap = (int)sq->num("cap", 1); R.first = (int)sq->num("first", 1); R.rising = sq->num("rising", 0) != 0; R.total = max(1, min(R.total, 60));
    vector<float> have = sq->arr("have", {}); vector<int> k(c.N, 0); SquidTable T(R); for (int p = 0; p < c.N; p++) k[p] = p < (int)have.size() ? max(0, min((int)have[p], T.R.cap)) : 0;
    vector<vector<double>> d; T.deltas(k, d); bool any = false; for (int w = 0; w < c.N; w++) for (int i = 0; i < c.N; i++) { c.bonus[w][i] = (float)d[w][i]; if (d[w][i] != 0) any = true; }
    c.hasBonus = any; c.bonusSplit = sq->num("chop", 0) != 0;
}
static Config configFromJson(const JV& j) {
    Config c; c.N = (int)j.num("players", 6); c.N = max(2, min(MAXN, c.N)); c.sb = (float)j.num("sb", 0.5); c.bb = (float)j.num("bb", 1);
    float st = (float)j.num("stack", 100); for (int i = 0; i < MAXN; i++) c.stack[i] = st;
    vector<float> ss = j.arr("stacks", {}); for (size_t i = 0; i < ss.size() && i < MAXN; i++) if (ss[i] > 0) c.stack[i] = ss[i];
    c.anteType = (int)j.num("anteType", 0); c.ante = (float)j.num("ante", 0); if (c.ante <= 0) c.anteType = 0;
    c.straddle = j.num("straddle", 0) != 0 && c.N >= 3; c.straddleSize = (float)j.num("straddleSize", 2);
    c.rakePct = (float)j.num("rakePct", 5) / 100.f; c.rakeCap = (float)j.num("rakeCap", 0.6); c.noFlopNoDrop = j.num("noFlopNoDrop", 1) != 0;
    c.openSize = (float)j.num("openSize", 2.5); c.sbOpen = (float)j.num("sbOpen", 3.0); c.isoPerLimper = (float)j.num("isoPerLimper", 1); c.bbIso = (float)j.num("bbIso", 3.5);
    c.tbIP = (float)j.num("threeBetIP", 3.4); c.tbOOP = (float)j.num("threeBetOOP", 4.4); c.tbBvB = (float)j.num("threeBetBvB", 3.0); c.sqzPerCaller = (float)j.num("squeezePerCaller", 1);
    c.fbIP = (float)j.num("fourBetIP", 2.2); c.fbOOP = (float)j.num("fourBetOOP", 2.5); c.fbCold = (float)j.num("fourBetCold", 2.35);
    c.maxRaises = (int)j.num("maxRaises", 4); c.allinFrac = (float)j.num("allinFrac", 0.45); c.jamBelow = (float)j.num("jamBelow", 0); c.rejamBelow = (float)j.num("rejamBelow", 0); c.pushFold = j.num("pushFold", 0) != 0;
    c.maxCallers = (int)j.num("maxCallers", 9);
    c.limpMode = (int)j.num("limpMode", 1); c.coldCallMask = (int)j.num("coldCallMask", 0x1FF);
    squidFromJson(c, j);
    c.nE = max(2, min(60, (int)j.num("flopTurnGroups", 12))); c.nR = max(2, min(120, (int)j.num("riverGroups", 20))); c.spread = j.num("spread", 1) != 0; c.rel = max(1, min(4, (int)j.num("strongSplit", 1)));
    while (c.nE * (c.spread ? 2 : 1) * c.rel > 250) c.nE--; while (c.nR * c.rel > 250) c.nR--;
    c.bet2 = j.arr("bet2", c.bet2); c.raise2 = j.arr("raise2", c.raise2); c.cap2 = (int)j.num("cap2", c.cap2);
    c.bet3 = j.arr("bet3", c.bet3); c.raise3 = j.arr("raise3", c.raise3); c.cap3 = (int)j.num("cap3", c.cap3);
    c.bet4 = j.arr("bet4", c.bet4); c.raise4 = j.arr("raise4", c.raise4); c.cap4 = (int)j.num("cap4", c.cap4);
    c.allinThr = (float)j.num("allinThr", 0.67); c.jamSPR = (float)j.num("jamSPR", 1.2);
    const JV* b = j.get("bonus"); if (b && b->t == JV::ARR) { c.hasBonus = true; for (size_t w = 0; w < b->a.size() && w < MAXN; w++) for (size_t i = 0; i < b->a[w].a.size() && i < MAXN; i++) c.bonus[w][i] = (float)b->a[w].a[i].n; }
    // squid / stand-up game: whoever wins a pot gets a squid (sits down); when one seat is left without, it pays `value` to every other seat.
    // The table below assumes each later pot is equally likely to go to any seat (the same idea as ICM in tournaments).
    const JV* sq = j.get("squid"); if (sq && sq->t == JV::OBJ) { float X = (float)sq->num("value", 0); vector<float> have = sq->arr("have", {}); bool has[MAXN]; int m = 0; for (int p = 0; p < c.N; p++) { has[p] = p < (int)have.size() && have[p] != 0; if (!has[p]) m++; }
        if (X > 0 && m >= 2) { c.hasBonus = true; memset(c.bonus, 0, sizeof c.bonus); for (int w = 0; w < c.N; w++) if (!has[w]) for (int i = 0; i < c.N; i++) c.bonus[w][i] = i == w ? c.N * X / m : has[i] ? 0 : -c.N * X / (m * (m - 1.0f)); } }
    { auto clean = [](vector<float> v) { vector<float> o; for (float x : v) if (x > 1 && x < 50 && o.size() < 3) o.push_back(x); sort(o.begin(), o.end()); o.erase(unique(o.begin(), o.end()), o.end()); return o; };
      c.openSizes = clean(j.arr("openSizes", {})); c.tbIPs = clean(j.arr("threeBetIPs", {})); c.tbOOPs = clean(j.arr("threeBetOOPs", {})); c.checkDown = j.num("checkDown", 0) != 0; }
    // tournament prizes: "icm":{"payouts":[50,30,20]}. No rake in a tournament.
    const JV* ic = j.get("icm"); if (ic && ic->t == JV::OBJ) { vector<float> pz = ic->arr("payouts", {}); while (!pz.empty() && pz.back() <= 0) pz.pop_back(); if ((int)pz.size() > c.N) pz.resize(c.N);
        float tot = 0; bool ok = !pz.empty(); for (float x : pz) { if (x < 0) ok = false; tot += x; } if (ok && tot > 0) { c.icm = true; c.payouts = pz; c.rakePct = 0; c.rakeCap = 0; } }
    // bounties: "bounty":{"type":"ko"|"pko"|"mystery", ...}. Only read together with prizes.
    //   ko / pko:  "heads":[...] one per seat, or "head":x for all;  pko also "cashShare" (0.5)
    //   mystery:   "envelopes":[[value,count],...] still in the pool, or "average":x,"count":n;  "live":0 before the bounty stage starts
    //   any type:  "pool":x  all bounty money still to be won, when that is more than what sits at this table
    const JV* bo = j.get("bounty"); if (c.icm && bo && bo->t == JV::OBJ) { const JV* ty = bo->get("type"); string t = ty && ty->t == JV::STR ? ty->s : "ko"; double pool = 0;
        if (t == "mystery") { double sum = 0, cnt = 0; const JV* en = bo->get("envelopes");
            if (en && en->t == JV::ARR) for (auto& e : en->a) { if (e.t == JV::ARR && e.a.size() >= 2 && e.a[0].n > 0 && e.a[1].n > 0) { sum += e.a[0].n * e.a[1].n; cnt += e.a[1].n; } }
            if (cnt <= 0) { double av = bo->num("average", 0), k = bo->num("count", 0); if (av > 0 && k > 0) { sum = av * k; cnt = k; } }
            if (cnt > 0) { bool live = bo->num("live", 1) != 0; for (int i = 0; i < c.N; i++) c.koHead[i] = live ? (float)(sum / cnt) : 0; c.koCash = 1; pool = sum; } }
        else { float h = (float)bo->num("head", 0); vector<float> hs = bo->arr("heads", {}); for (int i = 0; i < c.N; i++) { c.koHead[i] = i < (int)hs.size() ? max(0.f, hs[i]) : max(0.f, h); pool += c.koHead[i]; }
            c.koCash = t == "pko" ? (float)min(1.0, max(0.0, bo->num("cashShare", 0.5))) : 1; }
        pool = max(pool, bo->num("pool", 0)); if (pool > 0) { c.ko = true; c.koPool = (float)pool; } }
    if (c.icm) { c.fgs = j.num("fgs", 0) != 0 ? 1 : 0; c.fgsDeals = max(1000.0, min(5e7, j.num("fgsDeals", 200000))); }
    c.threads = max(1, (int)j.num("threads", 1)); c.maxSeconds = j.num("maxSeconds", 0); c.maxIters = j.num("maxIters", 0); c.memLimitMB = j.num("memLimitMB", 4000); c.flushEvery = max(1, (int)j.num("flushEvery", 32)); c.seed = (u64)j.num("seed", 1);
    return c;
}

// ================================================================ tournament prize shares (ICM, Malmuth-Harville)
// The chance of finishing first is a seat's share of the chips; the chance of each later place is worked out the
// same way among the seats that are left. eq[i] is the prize money seat i expects. Seats with no chips get nothing here.
static void icmShares(const double* stack, int n, const float* pay, int np, double* eq) {
    int K = min(np, n); double T = 0; for (int i = 0; i < n; i++) { eq[i] = 0; T += stack[i]; }
    if (K <= 0 || T <= 0) return;
    static thread_local vector<double> f, used; int M = 1 << n; if ((int)f.size() < M) { f.resize(M); used.resize(M); }
    for (int m = 0; m < M; m++) f[m] = 0; f[0] = 1; used[0] = 0;
    for (int m = 0; m < M; m++) { double fm = f[m]; if (fm <= 0) continue; int k = __builtin_popcount((u32)m); if (k >= K) continue; double left = T - used[m]; if (left <= 1e-12) continue;
        for (int i = 0; i < n; i++) { if ((m >> i & 1) || stack[i] <= 0) continue; double p = fm * stack[i] / left; eq[i] += p * pay[k]; if (k + 1 < K) { int m2 = m | 1 << i; f[m2] += p; used[m2] = used[m] + stack[i]; } } }
}
// Prize money every seat expects with these chips. A seat with no chips is out: seats that go out in the same hand
// take the places below everyone still in, the bigger starting stack finishing higher (equal stacks share).
static void icmAfterHand(const Config& cfg, const double* endStack, double* eq) {
    int N = cfg.N, live[MAXN], out[MAXN], nl = 0, no = 0; double ls[MAXN], le[MAXN];
    for (int j = 0; j < N; j++) { if (endStack[j] > 1e-4) { live[nl] = j; ls[nl++] = endStack[j]; } else out[no++] = j; eq[j] = 0; }
    int np = (int)cfg.payouts.size(); icmShares(ls, nl, cfg.payouts.data(), np, le); for (int k = 0; k < nl; k++) eq[live[k]] = le[k];
    sort(out, out + no, [&](int a, int b) { return cfg.stack[a] > cfg.stack[b]; });
    for (int a = 0; a < no;) { int b = a; while (b < no && cfg.stack[out[b]] == cfg.stack[out[a]]) b++; double sum = 0; for (int k = a; k < b; k++) { int place = nl + k; if (place < np) sum += cfg.payouts[place]; } for (int k = a; k < b; k++) eq[out[k]] = sum / (b - a); a = b; }
}

// ================================================================ knockout bounties
// A seat is knocked out when it was in at the showdown and has no chips afterwards. Its bounty goes to whoever won its
// last chips: the best hand among the seats that put in at least as much (shared if they tie). cash[i] is what seat i
// is paid in this hand. Returns the bounty money paid out.
static double koCashOut(const Config& cfg, const float* contrib, u32 alive, const int* rk, const double* endStack, double* cash) {
    int N = cfg.N; double paid = 0; for (int i = 0; i < N; i++) cash[i] = 0;
    for (int j = 0; j < N; j++) { if (!(alive >> j & 1) || endStack[j] > 1e-4 || cfg.koHead[j] <= 0) continue;
        int best = -1, cnt = 0; for (int i = 0; i < N; i++) if (i != j && (alive >> i & 1) && contrib[i] >= contrib[j] - 1e-6f) { if (rk[i] > best) { best = rk[i]; cnt = 1; } else if (rk[i] == best) cnt++; }
        if (cnt == 0) continue; double b = (double)cfg.koHead[j] * cfg.koCash;
        for (int i = 0; i < N; i++) if (i != j && (alive >> i & 1) && contrib[i] >= contrib[j] - 1e-6f && rk[i] == best) cash[i] += b / cnt;
        paid += b; }
    return paid;
}
// Bounty money not paid in this hand is still to be won: every seat is credited its share of the chips times that money.
static void koFuture(const Config& cfg, const double* stack, double pool, double* eq) {
    double T = 0; for (int j = 0; j < cfg.N; j++) T += max(stack[j], 0.0); if (T <= 0 || pool <= 0) return; for (int j = 0; j < cfg.N; j++) eq[j] += max(stack[j], 0.0) / T * pool;
}
// What every seat's stack is worth before the hand: prize share plus share of the bounty money. Returns all the money in play.
static double tourneyStart(const Config& cfg, double* eq) {
    double st[MAXN], tot = 0; for (int j = 0; j < cfg.N; j++) st[j] = cfg.stack[j]; icmAfterHand(cfg, st, eq); for (float x : cfg.payouts) tot += x;
    if (cfg.ko) { koFuture(cfg, st, cfg.koPool, eq); tot += cfg.koPool; } return tot;
}

// ================================================================ chips: who gets what when a pot ends
// c[j]: chips seat j put in as bets (blinds included). dead: antes already in the middle. alive: seats still in.
// rk[j]: strength of seat j's hand (only read for seats that are alive). Returns the chips seat `me` is paid,
// and adds any winner-dependent bonus for `me` to *bonusOut. Rake comes off the contested pot only.
static float settleFor(const Config& cfg, int me, const float* cin, u32 alive, float dead, const int* rk, bool flopSeen, float* bonusOut) {
    int N = cfg.N; float c[MAXN]; for (int j = 0; j < N; j++) c[j] = cin[j];
    // an uncalled bet goes back first
    float refund = 0; { int top = -1; for (int j = 0; j < N; j++) if ((alive >> j & 1) && (top < 0 || c[j] > c[top])) top = j;
        float second = 0; for (int j = 0; j < N; j++) if (j != top && c[j] > second) second = c[j];
        if (top >= 0 && c[top] > second) { if (top == me) refund = c[top] - second; c[top] = second; } }
    float lv[MAXN]; int nl = 0; for (int j = 0; j < N; j++) if (alive >> j & 1) lv[nl++] = c[j];
    sort(lv, lv + nl); nl = (int)(unique(lv, lv + nl) - lv);
    float prev = 0, pot = 0, mine = 0; bool first = true;
    for (int l = 0; l < nl; l++) { float L = lv[l], layer = first ? dead : 0;
        for (int j = 0; j < N; j++) layer += min(c[j], L) - min(c[j], prev);
        int best = -1, cnt = 0; bool meIn = false;
        for (int j = 0; j < N; j++) if ((alive >> j & 1) && c[j] >= L) { if (best < 0 || rk[j] > best) { best = rk[j]; cnt = 1; meIn = j == me; } else if (rk[j] == best) { cnt++; if (j == me) meIn = true; } }
        pot += layer; if (meIn) mine += layer / cnt;
        if (first && bonusOut && cfg.hasBonus) { float b = 0; for (int j = 0; j < N; j++) if ((alive >> j & 1) && c[j] >= L && rk[j] == best) b += cfg.bonus[j][me]; if (cnt == 1 || cfg.bonusSplit) *bonusOut += b / cnt; }
        if (L > 0 || dead > 0) first = false; prev = L; }
    // chips above the highest live level from folded players cannot exist; the pot is complete here
    float rake = (flopSeen || !cfg.noFlopNoDrop) ? min(cfg.rakeCap, cfg.rakePct * pot) : 0;
    if (pot > 0) mine *= (pot - rake) / pot;
    return mine + refund;
}

// ================================================================ preflop tree
struct PState {
    float bet[MAXN], stack[MAXN], ante[MAXN]; float dead, cur, lastInc; u16 folded, allin, need, acted; int8_t nRaises, nCallers, aggr, toAct; u16 raisers, vpip;
};
enum { T_DECIDE = 0, T_FOLDWIN = 1, T_FLOP = 2, T_SHOW = 3 };
struct PNode;
struct PreNode {
    u8 type = T_DECIDE, player = 0, nA = 0; u8 atype[MAXA]; float ato[MAXA]; int child[MAXA]; int parent = -1; u8 pact = 0; int di = -1;   // di: index among decision nodes
    PState st; atomic<PNode*> root{nullptr};
    PreNode() {} PreNode(const PreNode& o) { type = o.type; player = o.player; nA = o.nA; memcpy(atype, o.atype, sizeof atype); memcpy(ato, o.ato, sizeof ato); memcpy(child, o.child, sizeof child); parent = o.parent; pact = o.pact; di = o.di; st = o.st; root.store(o.root.load()); }
};
// one letter per action for writing a line of play: F fold, X check, C call, A all-in; raises are R, S, T from the smallest size up
struct PreNode; static inline char actLetter(const u8* atype, int a) { static const char* L = "FXCRA"; if (atype[a] != 3) return L[atype[a]]; int k = 0; for (int i = 0; i < a; i++) if (atype[i] == 3) k++; return "RST"[k < 3 ? k : 2]; }
struct Game {
    Config cfg; int N; vector<PreNode> nodes; int nDecide = 0, nFlopTerm = 0, nShowTerm = 0;
    int order[MAXN];            // preflop action order: order[k] is the seat that acts k-th
    int postPos[MAXN], postOrder[MAXN];   // postflop: postOrder[k] is the seat that acts k-th
    int sbSeat, bbSeat, btnSeat;
    vector<string> names;
    int nextNeed(const PState& s, int after) const { int k = 0; while (order[k] != after) k++; for (int i = 1; i <= N; i++) { int p = order[(k + i) % N]; if (s.need >> p & 1) return p; } return -1; }
    void setup() {
        N = cfg.N; names = seatNames(N);
        if (N == 2) { sbSeat = 0; bbSeat = 1; btnSeat = 0; postPos[0] = 1; postPos[1] = 0; }
        else { sbSeat = N - 2; bbSeat = N - 1; btnSeat = N - 3; for (int s = 0; s < N; s++) postPos[s] = s == sbSeat ? 0 : s == bbSeat ? 1 : s + 2; }
        { vector<pair<int, int>> v; for (int s = 0; s < N; s++) v.push_back({postPos[s], s}); sort(v.begin(), v.end()); for (int k = 0; k < N; k++) postOrder[k] = v[k].second; }
        int start = cfg.straddle ? 1 : 0; for (int k = 0; k < N; k++) order[k] = (start + k) % N;
    }
    PState initial() const {
        PState s; memset(&s, 0, sizeof s); s.dead = 0;
        for (int p = 0; p < N; p++) { s.stack[p] = cfg.stack[p]; s.bet[p] = 0; s.ante[p] = 0; }
        auto payAnte = [&](int p, float a) { a = min(a, s.stack[p]); s.stack[p] -= a; s.ante[p] += a; s.dead += a; };
        if (cfg.anteType == 1) for (int p = 0; p < N; p++) payAnte(p, cfg.ante);
        else if (cfg.anteType == 2) payAnte(bbSeat, cfg.ante);
        else if (cfg.anteType == 3) payAnte(btnSeat, cfg.ante);
        auto post = [&](int p, float a) { a = min(a, s.stack[p]); s.stack[p] -= a; s.bet[p] += a; };
        post(sbSeat, cfg.sb); post(bbSeat, cfg.bb); if (cfg.straddle) post(0, cfg.straddleSize * cfg.bb);
        s.cur = cfg.straddle ? cfg.straddleSize * cfg.bb : cfg.bb; s.lastInc = s.cur; s.aggr = -1; s.raisers = 0;
        for (int p = 0; p < N; p++) { if (s.stack[p] <= 0) s.allin |= 1 << p; else s.need |= 1 << p; }
        s.toAct = (int8_t)order[0]; if (!(s.need >> s.toAct & 1)) s.toAct = (int8_t)nextNeed(s, s.toAct);
        return s;
    }
    // list the actions at a preflop decision
    int actions(const PState& s, u8* at, float* ato) const {
        int p = s.toAct, n = 0; float toCall = s.cur - s.bet[p], total = s.bet[p] + s.stack[p];
        int others = 0; for (int q = 0; q < N; q++) if (q != p && !(s.folded >> q & 1) && !(s.allin >> q & 1)) others++;
        if (toCall > 1e-6f) { at[n] = A_FOLD; ato[n++] = s.bet[p]; }
        bool callOk = true;
        if (toCall > 1e-6f) {
            if (cfg.pushFold && s.nRaises == 0) callOk = false;
            else if (s.nRaises == 0) { // calling the blind: an open-limp or an over-limp
                bool firstIn = s.nCallers == 0;
                if (cfg.limpMode == 0) callOk = false; else if (cfg.limpMode == 1) callOk = firstIn && (p == sbSeat || (cfg.straddle && p == bbSeat));
                if (callOk && s.nCallers >= cfg.maxCallers && p != sbSeat && p != bbSeat) callOk = false;
            } else if (!(s.vpip >> p & 1) && p != bbSeat && !(cfg.straddle && p == 0) && !(cfg.coldCallMask >> p & 1)) callOk = false;
            else if (s.nRaises > 0 && s.nCallers >= cfg.maxCallers && p != bbSeat && !(s.vpip >> p & 1)) callOk = false;
        }
        if (toCall <= 1e-6f) { at[n] = A_CHECK; ato[n++] = s.bet[p]; }
        else if (callOk) { at[n] = A_CALL; ato[n++] = min(total, s.cur); }
        bool canRaise = !(s.acted >> p & 1) && s.stack[p] > toCall + 1e-6f && others > 0 && s.nRaises < cfg.maxRaises;
        if (canRaise) {
            bool ip = s.aggr >= 0 && postPos[p] > postPos[(int)s.aggr]; float tos[4]; int nt = 0;
            const vector<float>* many = s.nRaises == 0 ? (p == bbSeat ? nullptr : &cfg.openSizes) : s.nRaises == 1 ? (ip ? &cfg.tbIPs : &cfg.tbOOPs) : nullptr;
            if (many && !many->empty() && !cfg.pushFold) { for (float m : *many) { float t = s.nRaises == 0 ? (m + (s.nCallers > 0 ? cfg.isoPerLimper * s.nCallers : 0)) * s.cur : (m + cfg.sqzPerCaller * s.nCallers) * s.cur; tos[nt++] = t; } }
            else { float to;
            if (s.nRaises == 0) { float base = (p == sbSeat && N > 2) ? cfg.sbOpen : (p == bbSeat ? cfg.bbIso : cfg.openSize); if (s.nCallers > 0 && p != bbSeat) base += cfg.isoPerLimper * s.nCallers; else if (p == bbSeat && s.nCallers > 1) base += cfg.isoPerLimper * (s.nCallers - 1); to = base * s.cur; }
            else if (s.nRaises == 1) { float m = (s.aggr == sbSeat && p == bbSeat) ? cfg.tbBvB : ip ? cfg.tbIP : cfg.tbOOP; to = (m + cfg.sqzPerCaller * s.nCallers) * s.cur; }
            else if (s.nRaises == 2) { float m = !(s.raisers >> p & 1) ? cfg.fbCold : ip ? cfg.fbIP : cfg.fbOOP; to = m * s.cur; }
            else to = total;
            tos[nt++] = to; }
            bool anyJam = false, anyRaise = false; float lastTo = -1;
            for (int k = 0; k < nt; k++) { float to = max(tos[k], s.cur + s.lastInc);
                bool jam = cfg.pushFold || to >= cfg.allinFrac * total || to >= total - 1e-6f || s.nRaises + 1 >= cfg.maxRaises;
                if (jam) { anyJam = true; continue; } if (to <= lastTo + 1e-4f) continue;
                at[n] = A_RAISE; ato[n++] = to; lastTo = to; anyRaise = true; }
            float jb = s.nRaises > 0 && cfg.rejamBelow > 0 ? cfg.rejamBelow : cfg.jamBelow;
            if (anyJam || (anyRaise && jb > 0 && total <= jb + 1e-6f)) { at[n] = A_ALLIN; ato[n++] = total; }
        }
        return n;
    }
    PState apply(const PState& s0, int atype, float to) const {
        PState s = s0; int p = s.toAct;
        if (atype == A_FOLD) { s.folded |= 1 << p; }
        else if (atype == A_CHECK) { }
        else { s.vpip |= 1 << p; float put = min(to - s.bet[p], s.stack[p]); float nb = s.bet[p] + put; s.stack[p] -= put; s.bet[p] = nb; if (s.stack[p] <= 1e-6f) { s.stack[p] = 0; s.allin |= 1 << p; }
            if (nb > s.cur + 1e-6f) { float inc = nb - s.cur; u16 live = (u16)(((1 << N) - 1) & ~s.folded & ~s.allin & ~(1 << p));
                if (inc >= s.lastInc - 1e-6f) { s.lastInc = inc; s.nRaises++; s.nCallers = 0; s.aggr = (int8_t)p; s.raisers |= 1 << p; s.acted = 0; s.need = live; }
                else { for (int q = 0; q < N; q++) if ((live >> q & 1) && s.bet[q] < nb - 1e-6f) s.need |= 1 << q; }
                s.cur = nb; }
            else s.nCallers++; }
        s.acted |= 1 << p; s.need &= ~(1 << p);
        // a seat with nothing to call and nobody left to bet against has no decision
        for (int q = 0; q < N; q++) if (s.need >> q & 1) { int others = 0; for (int r = 0; r < N; r++) if (r != q && !(s.folded >> r & 1) && !(s.allin >> r & 1)) others++; if (others == 0 && s.cur - s.bet[q] <= 1e-6f) s.need &= ~(1 << q); }
        s.toAct = s.need ? (int8_t)nextNeed(s, p) : -1;
        return s;
    }
    int typeOf(const PState& s) const {
        int alive = 0, live = 0; for (int q = 0; q < N; q++) if (!(s.folded >> q & 1)) { alive++; if (!(s.allin >> q & 1)) live++; }
        if (alive == 1) return T_FOLDWIN; if (s.need) return T_DECIDE;
        if (cfg.checkDown || (cfg.icm && cfg.pushFold)) return T_SHOW;   // no betting after the flop: callers with chips behind check the hand down
        return live >= 2 ? T_FLOP : T_SHOW;
    }
    size_t maxNodes = 4000000; bool tooBig = false;
    int build(const PState& s, int parent, int pact) {
        if (nodes.size() >= maxNodes) { tooBig = true; return -1; }
        int id = (int)nodes.size(); nodes.emplace_back(); { PreNode& n = nodes[id]; n.st = s; n.parent = parent; n.pact = (u8)pact; n.type = (u8)typeOf(s); }
        int ty = nodes[id].type;
        if (ty == T_DECIDE) { u8 at[MAXA]; float ato[MAXA]; int na = actions(s, at, ato); nodes[id].player = (u8)s.toAct; nodes[id].nA = (u8)na; nodes[id].di = nDecide++;
            for (int a = 0; a < na; a++) { nodes[id].atype[a] = at[a]; nodes[id].ato[a] = ato[a]; }
            for (int a = 0; a < na; a++) { int ch = build(apply(s, at[a], ato[a]), id, a); nodes[id].child[a] = ch; } }
        else if (ty == T_FLOP) nFlopTerm++; else if (ty == T_SHOW) nShowTerm++;
        return id;
    }
    void buildTree() { setup(); nodes.clear(); nodes.reserve(1024); nDecide = nFlopTerm = nShowTerm = 0; tooBig = false; build(initial(), -1, 0); }
};

// ================================================================ postflop betting
struct PS { float contrib[MAXN], stack[MAXN], sbet[MAXN]; float dead, cur, lastInc; u16 alive, allin, need, acted; int8_t street, toAct, nRaises, np; };
struct PAct { u8 type; float put; };
// One byte per decision node. Workers hold it only while they copy a node's regrets out or add
// their update in, so every read sees a whole update and no update is lost.
struct NodeLock { atomic<u8> f{0};
    inline void lock() { for (int spin = 0;;) { if (!f.exchange(1, memory_order_acquire)) return; while (f.load(memory_order_relaxed)) { if (++spin > 200) { this_thread::yield(); spin = 0; } } } }
    inline void unlock() { f.store(0, memory_order_release); } };
struct LockGuard { NodeLock& l; explicit LockGuard(NodeLock& x) : l(x) { l.lock(); } ~LockGuard() { l.unlock(); } LockGuard(const LockGuard&) = delete; };
// Regrets are read without a lock (each number is read whole; a read during an update sees a mix of old and
// new numbers of the row, which regret matching does not mind). Writers still take the node's lock, so no
// update is lost. Reading without the lock matters for speed: taking a lock writes to memory that every
// other worker passing through the same node also needs.
static inline float ldf(const float* p) { float v; __atomic_load(const_cast<float*>(p), &v, __ATOMIC_RELAXED); return v; }
static inline void stf(float* p, float v) { __atomic_store(p, &v, __ATOMIC_RELAXED); }
struct PNode { atomic<PNode*> ch[MAXA]; float* reg; u8 nA, street; };
// A worker's own updates to preflop nodes wait here and are added to the shared tables every few deals.
// The nodes at the top of the tree are visited by every worker on every deal; without this they all
// write to the same memory all the time and extra cores add almost nothing.
struct WSlot { int di, nA; bool ev; float r[NC * MAXA], e[NC * MAXA], cn[NC]; };
struct WBuf { enum { BITS = 9, S = 1 << BITS }; vector<WSlot> slot; vector<int> used; int since = 0; WBuf() : slot(S) { for (auto& x : slot) x.di = -1; used.reserve(S); } };

struct Deal { int board[5]; int hole[MAXN][2]; int hidx[MAXN]; bool havePost; u32 rk[NH]; u8 bk[3][NH]; };

struct Solver {
    Game g; Config& cfg = g.cfg; int N;
    // preflop storage: per decision node, 169 classes x actions
    vector<float> reg; vector<double> avg, evs, evn; vector<int> off;   // off[di] = start of the node's block in reg/avg/evs
    // buckets
    int nbF, nbT, nbR; u8 eBin[256]; u8 sThrF[64], sThrT[64]; vector<float> rThr; vector<u8> relF, relT; vector<float> relR;   // rel*: cut points of the strong-range split per group
    vector<u8> flopBk, turnBk;   // finished flop/turn bucket for every canonical board and hand, for this detail setting
    atomic<u64> iters{0}; atomic<u64> postNodes{0}; atomic<u64> postBytes{0}; atomic<bool> stopFlag{false}; atomic<bool> memFull{false};
    atomic<double> elapsed{0}; double avgWeight = 0;
    // Threading. reg/avg/evs/evn of a preflop node are guarded by preLk[di]; a postflop node's regrets by its own lock.
    // stopFlag is only ever an outside request to stop; run() ends its own workers with `quit`, so a solve that
    // finished by itself can be continued.
    // The locks are spread out (up to one per 64-byte cache line, within about 8 MB) so that workers locking
    // different nodes do not keep invalidating each other's cache line.
    mutable vector<NodeLock> preLk; size_t preLkStride = 1; inline NodeLock& lockOf(int di) const { return preLk[(size_t)di * preLkStride]; }
    // Postflop nodes share 4,096 locks, each on its own cache line and away from the nodes themselves.
    mutable vector<NodeLock> postLk; inline NodeLock& plock(const PNode* n) const { return postLk[(size_t)((((u64)(size_t)n >> 4) * 0x9E3779B97F4A7C15ull) >> 52) * 64]; }
    atomic<bool> quit{false};
    // Gate: lets one thread stop every worker between two deals (used to write a checkpoint that is one moment in time).
    mutable mutex gateMu, exclMu; mutable condition_variable gateCv; mutable int gateRunning = 0; mutable bool gatePaused = false; mutable atomic<bool> pauseFlag{false};
    void gateEnter() const { unique_lock<mutex> lk(gateMu); gateCv.wait(lk, [&] { return !gatePaused; }); gateRunning++; }
    void gateLeave() const { { lock_guard<mutex> lk(gateMu); gateRunning--; } gateCv.notify_all(); }
    void gatePark() const { unique_lock<mutex> lk(gateMu); if (!gatePaused) return; gateRunning--; gateCv.notify_all(); gateCv.wait(lk, [&] { return !gatePaused; }); gateRunning++; }
    struct Paused { const Solver& s; explicit Paused(const Solver& x) : s(x) { s.exclMu.lock(); unique_lock<mutex> lk(s.gateMu); s.gatePaused = true; s.pauseFlag.store(true); s.gateCv.wait(lk, [&] { return s.gateRunning == 0; }); }
        ~Paused() { { lock_guard<mutex> lk(s.gateMu); s.gatePaused = false; s.pauseFlag.store(false); } s.gateCv.notify_all(); s.exclMu.unlock(); } Paused(const Paused&) = delete; };
    string tablePath = "preflop_tables.bin";
    function<void(const string&)> log = [](const string& s) { fprintf(stderr, "%s\n", s.c_str()); };

    // ---------------------------------------------------------------- buckets
    void initBuckets(int threads) {
        int base = cfg.nE * (cfg.spread ? 2 : 1), m = cfg.rel; nbF = nbT = base * m; nbR = cfg.nR * m;
        // strength groups: equal shares of all (board, hand) pairs, finer at the top
        u64 hist[256] = {0}; for (u8 e : TURN_E) hist[e]++; for (u8 e : FLOP_E) hist[e] += 8; hist[255] = 0;
        u64 tot = 0; for (int i = 0; i < 255; i++) tot += hist[i];
        vector<double> cut(cfg.nE + 1); for (int k = 0; k <= cfg.nE; k++) cut[k] = 1.0 - pow(1.0 - (double)k / cfg.nE, 1.35);
        { u64 acc = 0; int b = 0; for (int e = 0; e < 255; e++) { while (b < cfg.nE - 1 && (double)acc / tot >= cut[b + 1]) b++; eBin[e] = (u8)b; acc += hist[e]; } eBin[255] = 0; }
        auto medians = [&](const vector<u8>& E, const vector<u8>& S, u8* thr) { vector<vector<u32>> h(cfg.nE, vector<u32>(256, 0)); size_t step = E.size() > 4000000 ? 7 : 1;
            for (size_t i = 0; i < E.size(); i += step) if (E[i] != 255) h[eBin[E[i]]][S[i]]++;
            for (int b = 0; b < cfg.nE; b++) { u64 t = 0, a = 0; for (int s = 0; s < 256; s++) t += h[b][s]; int s = 0; for (; s < 256; s++) { a += h[b][s]; if (a * 2 >= t) break; } thr[b] = (u8)min(255, s); } };
        medians(FLOP_E, FLOP_S, sThrF); medians(TURN_E, TURN_S, sThrT);
        auto relCuts = [&](const vector<u8>& E, const vector<u8>& Sd, const vector<u8>& Rl, const u8* sThr, vector<u8>& out) { out.assign((size_t)base * (m - 1 > 0 ? m - 1 : 1), 255); if (m <= 1) return; vector<vector<u32>> h(base, vector<u32>(256, 0)); size_t step = E.size() > 4000000 ? 7 : 1;
            for (size_t i = 0; i < E.size(); i += step) if (E[i] != 255) { int b = eBin[E[i]]; int gI = cfg.spread ? b * 2 + (Sd[i] > sThr[b]) : b; h[gI][Rl[i]]++; }
            for (int gI = 0; gI < base; gI++) { u64 t = 0; for (int x = 0; x < 256; x++) t += h[gI][x]; u64 a = 0; int k = 1; for (int x = 0; x < 256 && k < m; x++) { a += h[gI][x]; while (k < m && a * m >= t * k) { out[(size_t)gI * (m - 1) + k - 1] = (u8)x; k++; } } } };
        relCuts(FLOP_E, FLOP_S, FLOP_R, sThrF, relF); relCuts(TURN_E, TURN_S, TURN_R, sThrT, relT);
        // river groups from a sample of boards
        Rng r; r.seed(12345); vector<float> all; vector<pair<float, float>> both; vector<u32> rk(NH); vector<float> hs(NH), hs2(NH); int nR = cfg.nR;
        for (int it = 0; it < 600; it++) { int b[5]; for (int i = 0; i < 5; i++) { again: b[i] = r.below(52); for (int j = 0; j < i; j++) if (b[j] == b[i]) goto again; } riverStrength(b, rk.data(), hs.data(), hs2.data()); for (int h = 0; h < NH; h += 3) if (hs[h] >= 0) { all.push_back(hs[h]); both.push_back({hs[h], hs2[h]}); } }
        sort(all.begin(), all.end()); rThr.resize(nR - 1); for (int k = 1; k < nR; k++) { double q = 1.0 - pow(1.0 - (double)k / nR, 1.5); rThr[k - 1] = all[min(all.size() - 1, (size_t)(q * all.size()))]; }
        // A hand's river strength is always a whole number of 1/1980ths, so the group lookup is tabulated once.
        for (int q = 0; q <= 1980; q++) rBaseTab[q] = (u8)riverBase(((float)q * 0.5f) / 990.0f);
        relR.assign((size_t)nR * (m - 1 > 0 ? m - 1 : 1), 2.0f);
        if (m > 1) { vector<vector<float>> per(nR); for (auto& x : both) per[riverBase(x.first)].push_back(x.second); for (int b = 0; b < nR; b++) { sort(per[b].begin(), per[b].end()); for (int k = 1; k < m; k++) relR[(size_t)b * (m - 1) + k - 1] = per[b].empty() ? 2.0f : per[b][min(per[b].size() - 1, per[b].size() * k / m)]; } }
        // Finish the flop/turn bucket calculation once here. During a solve, dealPost only
        // permutes these bytes for the dealt board instead of recomputing every bucket.
        flopBk.resize(FLOP_E.size()); turnBk.resize(TURN_E.size());
        runParallel(max(1, threads), (int)FLOPKEY.size(), [&](int fi) {
            size_t at = (size_t)fi * NH;
            for (int h = 0; h < NH; h++) flopBk[at + h] = (u8)streetBucket(FLOP_E[at + h], FLOP_S[at + h], FLOP_R[at + h], sThrF, relF);
        });
        runParallel(max(1, threads), (int)TURNKEY.size(), [&](int ti) {
            size_t at = (size_t)ti * NH;
            for (int h = 0; h < NH; h++) turnBk[at + h] = (u8)streetBucket(TURN_E[at + h], TURN_S[at + h], TURN_R[at + h], sThrT, relT);
        });
    }
    inline int riverBase(float hs) const { int lo = 0, hi = cfg.nR - 1; while (lo < hi) { int m = (lo + hi) / 2; if (hs >= rThr[m]) lo = m + 1; else hi = m; } return lo; }
    u8 rBaseTab[1981];
    inline int riverBucketFast(float hs, float hs2) const { int b = rBaseTab[(int)(hs * 1980.0f + 0.5f)], m = cfg.rel; if (m <= 1) return b; int k = 0; const float* c = &relR[(size_t)b * (m - 1)]; while (k < m - 1 && hs2 > c[k]) k++; return b * m + k; }
    inline int riverBucket(float hs, float hs2) const { int b = riverBase(hs), m = cfg.rel; if (m <= 1) return b; int k = 0; const float* c = &relR[(size_t)b * (m - 1)]; while (k < m - 1 && hs2 > c[k]) k++; return b * m + k; }
    inline int streetBucket(u8 e, u8 sd, u8 rl, const u8* sThr, const vector<u8>& rc) const { int b = eBin[e]; int gI = cfg.spread ? b * 2 + (sd > sThr[b]) : b; int m = cfg.rel; if (m <= 1) return gI; int k = 0; const u8* c = &rc[(size_t)gI * (m - 1)]; while (k < m - 1 && rl > c[k]) k++; return gI * m + k; }
    void dealPost(Deal& d) const {
        // Hands using a board card are not filled below; keep their bucket bytes defined
        // and in range rather than leaving stale or uninitialized values behind.
        memset(d.bk, 0, sizeof(d.bk));
        // Trees without flop decisions need exact showdown ranks only.
        if (g.nFlopTerm == 0) { riverStrength(d.board, d.rk, nullptr); d.havePost = true; return; }
        static thread_local float hs[NH], hs2[NH];
        bool two = cfg.rel > 1;
        int valid[1081], nValid = 0;
        riverStrength(d.board, d.rk, hs, two ? hs2 : nullptr, valid, &nValid);

        int f[3] = {d.board[0], d.board[1], d.board[2]};
        int t[4] = {d.board[0], d.board[1], d.board[2], d.board[3]};
        sort(f, f + 3); sort(t, t + 4);
        BoardLookup fl = FLOP_LOOKUP[flopLookupIndex(f[0], f[1], f[2])];
        BoardLookup tl = TURN_LOOKUP[turnLookupIndex(t[0], t[1], t[2], t[3])];
        const u8* flopRow = &flopBk[(size_t)fl.idx * NH];
        const u8* turnRow = &turnBk[(size_t)tl.idx * NH];
        const u16* flopPerm = PHAND[fl.perm];
        const u16* turnPerm = PHAND[tl.perm];

        // Only hands disjoint from the full board can be held or considered by a traverser.
        for (int i = 0; i < nValid; i++) {
            int h = valid[i];
            d.bk[0][h] = flopRow[flopPerm[h]];
            d.bk[1][h] = turnRow[turnPerm[h]];
            d.bk[2][h] = (u8)riverBucketFast(hs[h], two ? hs2[h] : 0);
        }
        d.havePost = true;
    }

    // ---------------------------------------------------------------- setup
    bool prepare(int threads, const function<void(double)>& tableProgress) {
        N = cfg.N; g.buildTree(); if (g.tooBig) return false; icmPrepare();
        off.assign(g.nDecide + 1, 0); size_t tot = 0; for (auto& n : g.nodes) if (n.type == T_DECIDE) { off[n.di] = (int)tot; tot += (size_t)NC * n.nA; }
        off[g.nDecide] = (int)tot; reg.assign(tot, 0); avg.assign(tot, 0); evs.assign(tot, 0); evn.assign((size_t)g.nDecide * NC, 0);
        preLkStride = (size_t)max(1.0, min(64.0, 8388608.0 / max(1, g.nDecide))); preLk = vector<NodeLock>((size_t)g.nDecide * preLkStride); postLk = vector<NodeLock>((size_t)4096 * 64);
        nbF = nbT = cfg.nE * (cfg.spread ? 2 : 1) * cfg.rel; nbR = cfg.nR * cfg.rel;
        if (g.nFlopTerm == 0) return true;   // no flop is ever played: the strength tables and buckets are not needed
        if (TURN_E.empty()) { if (!loadTables(tablePath)) { log("Building hand strength tables (one time)..."); buildTables(threads, tableProgress); saveTables(tablePath); } }
        initBuckets(threads); return true;
    }

    // ---------------------------------------------------------------- postflop actions
    int postActions(const PS& s, PAct* out) const {
        int p = s.toAct, n = 0; float pot = s.dead; for (int j = 0; j < N; j++) pot += s.contrib[j];
        float toCall = s.cur - s.sbet[p], st = s.stack[p];
        const vector<float>& bets = s.np == 2 ? cfg.bet2 : s.np == 3 ? cfg.bet3 : cfg.bet4; const vector<float>& raises = s.np == 2 ? cfg.raise2 : s.np == 3 ? cfg.raise3 : cfg.raise4; int cap = s.np == 2 ? cfg.cap2 : s.np == 3 ? cfg.cap3 : cfg.cap4;
        int others = __builtin_popcount((u32)(s.alive & ~s.allin & ~(1 << p)));
        auto add = [&](u8 t, float put) { for (int i = 0; i < n; i++) if (out[i].type != A_FOLD && fabsf(out[i].put - put) < 1e-4f) return; if (n < MAXA) { out[n].type = t; out[n].put = put; n++; } };
        if (toCall <= 1e-6f) { out[n].type = A_CHECK; out[n].put = 0; n++;
            if (others > 0) { for (float f : bets) { float b = max(f * pot, cfg.bb); if (b >= cfg.allinThr * st) add(A_ALLIN, st); else add(A_RAISE, b); }
                if (st <= cfg.jamSPR * pot) add(A_ALLIN, st); } }
        else { out[n].type = A_FOLD; out[n].put = 0; n++; out[n].type = A_CALL; out[n].put = min(toCall, st); n++;
            if (s.nRaises < cap && !(s.acted >> p & 1) && st > toCall + 1e-6f && others > 0) {
                for (float f : raises) { float to = s.cur + f * (pot + toCall); to = max(to, s.cur + s.lastInc); float put = to - s.sbet[p]; if (put >= cfg.allinThr * st) add(A_ALLIN, st); else add(A_RAISE, put); }
                if (st <= cfg.jamSPR * (pot + toCall)) add(A_ALLIN, st); } }
        return n;
    }
    int nextPost(const PS& s, int after) const { int k = 0; while (g.postOrder[k] != after) k++; for (int i = 1; i <= N; i++) { int p = g.postOrder[(k + i) % N]; if (s.need >> p & 1) return p; } return -1; }
    int firstPost(const PS& s) const { for (int k = 0; k < N; k++) { int p = g.postOrder[k]; if (s.need >> p & 1) return p; } return -1; }
    // returns 0 = more betting on this node's street or the next (s updated), 1 = showdown, 2 = everyone else folded
    int applyPost(PS& s, const PAct& a) const {
        int p = s.toAct;
        if (a.type == A_FOLD) { s.alive &= ~(1 << p); s.need &= ~(1 << p); if (__builtin_popcount((u32)s.alive) == 1) return 2; }
        else { if (a.put > 0) { s.stack[p] -= a.put; s.contrib[p] += a.put; s.sbet[p] += a.put; if (s.stack[p] <= 1e-6f) { s.stack[p] = 0; s.allin |= 1 << p; } }
            float nb = s.sbet[p];
            if (nb > s.cur + 1e-6f) { float inc = nb - s.cur; u16 live = (u16)(s.alive & ~s.allin & ~(1 << p));
                if (inc >= s.lastInc - 1e-6f || s.cur <= 1e-6f) { if (s.cur > 1e-6f) s.nRaises++; s.lastInc = inc; s.acted = 0; s.need = live; }
                else { for (int q = 0; q < N; q++) if ((live >> q & 1) && s.sbet[q] < nb - 1e-6f) s.need |= 1 << q; }
                s.cur = nb; }
            s.acted |= 1 << p; s.need &= ~(1 << p); }
        if (s.need) { s.toAct = (int8_t)nextPost(s, p); return 0; }
        // street is over
        for (;;) { if (s.street == 3) return 1; s.street++; for (int j = 0; j < N; j++) s.sbet[j] = 0; s.cur = 0; s.lastInc = cfg.bb; s.nRaises = 0; s.acted = 0; s.need = (u16)(s.alive & ~s.allin);
            if (__builtin_popcount((u32)s.need) <= 1) { s.need = 0; return 1; } s.toAct = (int8_t)firstPost(s); return 0; }
    }

    // ---------------------------------------------------------------- one traversal
    struct Arena { vector<float> buf; size_t top = 0; float* get(size_t n) { if (top + n > buf.size()) { fprintf(stderr, "arena overflow\n"); abort(); } float* p = &buf[top]; top += n; return p; } };
    struct Ctx { int trav; Deal* d; int nv; int vh[NH]; u8 vcls[NH]; u8 vb[3][NH]; u32 vrk[NH]; bool gathered; float w; Rng rng; Arena ar; float paidTrav; bool collect; WBuf* wb = nullptr; unordered_map<u64, array<float, MAXN>> icmSeen; };
    void gather(Ctx& cx) const { Deal& d = *cx.d; if (!d.havePost) dealPost(d); for (int k = 0; k < cx.nv; k++) { int h = cx.vh[k]; cx.vrk[k] = d.rk[h]; cx.vb[0][k] = d.bk[0][h]; cx.vb[1][k] = d.bk[1][h]; cx.vb[2][k] = d.bk[2][h]; } cx.gathered = true; }

    // ---- tournament prizes: what a finished hand is worth to seat `me`, in percent of the prize pool, counted from the start of the hand
    double icmStart[MAXN]; double icmScale = 0;   // prize share of every seat before the hand; 100 / prize pool
    void icmPrepare() { if (!cfg.icm) return; icmScale = 100.0 / tourneyStart(cfg, icmStart); }
    // rk: hand strength of every seat still in (higher wins). The answer for a set of final stacks is kept, because the same ones come up again and again.
    // How a hand ended: every seat's chips, the bounty money each seat was paid, and a key that names this ending.
    struct EndState { double end[MAXN], cash[MAXN], paid; u64 key; };
    void endOf(const float* contrib, u32 alive, float dead, const float* ante, const int* rk, bool flopSeen, EndState& e) const {
        u64 key = 1469598103934665603ull; e.paid = 0;
        for (int j = 0; j < N; j++) { e.end[j] = (double)cfg.stack[j] - contrib[j] - ante[j] + settleFor(cfg, j, contrib, alive, dead, rk, flopSeen, nullptr); if (e.end[j] < 0) e.end[j] = 0; key = (key ^ (u64)llround(e.end[j] * 2000.0)) * 1099511628211ull; }
        if (cfg.ko) { e.paid = koCashOut(cfg, contrib, alive, rk, e.end, e.cash); if (e.paid > 0) for (int j = 0; j < N; j++) key = (key ^ (u64)llround(e.cash[j] * 4000.0)) * 1099511628211ull; }
        e.key = key;
    }
    // prize money (and bounty money) every seat expects from that ending, valued where the hand stops
    void endMoney(const EndState& e, double* eq) const {
        icmAfterHand(cfg, e.end, eq);
        if (cfg.ko) { koFuture(cfg, e.end, cfg.koPool - e.paid, eq); if (e.paid > 0) for (int j = 0; j < N; j++) eq[j] += e.cash[j]; }
    }
    float icmValue(Ctx& cx, int me, const float* contrib, u32 alive, float dead, const float* ante, const int* rk, bool flopSeen) const {
        EndState e; endOf(contrib, alive, dead, ante, rk, flopSeen, e);
        auto it = cx.icmSeen.find(e.key); if (it != cx.icmSeen.end()) return it->second[me];
        array<float, MAXN> v; bool have = false;
        if (fgsReady) { auto f = fgsTab.find(e.key); if (f != fgsTab.end()) { v = f->second; have = true; } else fgsMiss.fetch_add(1, memory_order_relaxed); }
        if (!have) { double eq[MAXN]; endMoney(e, eq); for (int j = 0; j < MAXN; j++) v[j] = j < N ? (float)((eq[j] - icmStart[j]) * icmScale) : 0; }
        if (cx.icmSeen.size() > 300000) cx.icmSeen.clear(); cx.icmSeen.emplace(e.key, v); return v[me];
    }
    // everyone but seat w has folded
    float foldWinValue(Ctx& cx, int me, int w, const float* contrib, float dead, const float* ante, bool flopSeen) const {
        if (cfg.icm) { int rk[MAXN] = {0}; return icmValue(cx, me, contrib, 1u << w, dead, ante, rk, flopSeen); }
        if (w == me) return winAlone(w, contrib, dead, ante, flopSeen); return -(contrib[me] + ante[me]) + cfg.bonus[w][me];
    }

    // value for every traverser hand at a showdown
    float* showdown(Ctx& cx, const float* contrib, u32 alive, float dead, const float* ante, bool flopSeen) const {
        if (!cx.gathered) gather(cx);
        int me = cx.trav; Deal& d = *cx.d; float* out = cx.ar.get(cx.nv);
        u32 q[MAXN]; int m = 0; for (int j = 0; j < N; j++) if (j != me && (alive >> j & 1)) q[m++] = d.rk[d.hidx[j]];
        if (m <= 2) {   // the common heads-up / three-way showdown, without sort + lower_bound
            int rk[MAXN]; for (int j = 0; j < N; j++) rk[j] = -1;
            int md = m == 0 ? 0 : m == 2 && q[0] != q[1] ? 2 : 1, seen = 0;
            for (int j = 0; j < N; j++) if (j != me && (alive >> j & 1)) {
                rk[j] = md == 1 ? 1 : (q[seen] < q[1 - seen] ? 1 : 3); seen++;
            }
            float val[5]; float paid = contrib[me] + ante[me];
            for (int c = 0; c <= 2 * md; c++) { rk[me] = c; if (cfg.icm) { val[c] = icmValue(cx, me, contrib, alive, dead, ante, rk, flopSeen); continue; } float bonus = 0; val[c] = settleFor(cfg, me, contrib, alive, dead, rk, flopSeen, &bonus) - paid + bonus; }
            if (m == 0) { for (int k = 0; k < cx.nv; k++) out[k] = val[0]; }
            else if (md == 1) { u32 opp = q[0]; for (int k = 0; k < cx.nv; k++) { u32 r = cx.vrk[k]; out[k] = val[(r > opp) + (r >= opp)]; } }
            else { u32 lo = min(q[0], q[1]), hi = max(q[0], q[1]);
                for (int k = 0; k < cx.nv; k++) { u32 r = cx.vrk[k]; out[k] = val[(r > lo) + (r >= lo) + (r > hi) + (r >= hi)]; } }
            return out;
        }
        u32 qs[MAXN]; memcpy(qs, q, sizeof(u32) * m); sort(qs, qs + m); int md = (int)(unique(qs, qs + m) - qs);
        int rk[MAXN]; { int k = 0; for (int j = 0; j < N; j++) if (j != me && (alive >> j & 1)) { int pos = (int)(lower_bound(qs, qs + md, q[k]) - qs); rk[j] = 2 * pos + 1; k++; } else rk[j] = -1; }
        float val[2 * MAXN + 1]; float paid = contrib[me] + ante[me];
        for (int c = 0; c <= 2 * md; c++) { rk[me] = c; if (cfg.icm) { val[c] = icmValue(cx, me, contrib, alive, dead, ante, rk, flopSeen); continue; } float bonus = 0; val[c] = settleFor(cfg, me, contrib, alive, dead, rk, flopSeen, &bonus) - paid + bonus; }
        for (int k = 0; k < cx.nv; k++) { u32 r = cx.vrk[k]; int c = 0; for (int j = 0; j < md; j++) c += (r > qs[j]) + (r >= qs[j]); out[k] = val[c]; }
        return out;
    }
    float* constant(Ctx& cx, float v) const { float* out = cx.ar.get(cx.nv); for (int k = 0; k < cx.nv; k++) out[k] = v; return out; }
    float winAlone(int me, const float* contrib, float dead, const float* ante, bool flopSeen) const { int rk[MAXN] = {0}; float bonus = 0; float w = settleFor(cfg, me, contrib, 1u << me, dead, rk, flopSeen, &bonus); return w - contrib[me] - ante[me] + bonus; }

    PNode* newPNode(int nA, int street) {
        int nb = street == 1 ? nbF : street == 2 ? nbT : nbR; size_t bytes = sizeof(PNode) + sizeof(float) * nb * nA;
        // Check the limit and take the bytes in one step, so two workers cannot both squeeze under it.
        double lim = cfg.memLimitMB * 1048576.0; u64 cur = postBytes.load(memory_order_relaxed);
        for (;;) { if ((double)(cur + bytes) > lim) { memFull = true; return nullptr; } if (postBytes.compare_exchange_weak(cur, cur + bytes, memory_order_relaxed)) break; }
        PNode* n = (PNode*)calloc(1, sizeof(PNode)); float* r = n ? (float*)calloc((size_t)nb * nA, sizeof(float)) : nullptr;
        if (!n || !r) { free(n); free(r); postBytes.fetch_sub(bytes, memory_order_relaxed); memFull = true; return nullptr; }
        n->reg = r; n->nA = (u8)nA; n->street = (u8)street; postNodes.fetch_add(1, memory_order_relaxed); return n;
    }
    // a node that lost the race to be stored: give its memory and its count back
    void dropPNode(PNode* n) { int nb = n->street == 1 ? nbF : n->street == 2 ? nbT : nbR; size_t bytes = sizeof(PNode) + sizeof(float) * nb * n->nA; free(n->reg); free(n); postBytes.fetch_sub(bytes, memory_order_relaxed); postNodes.fetch_sub(1, memory_order_relaxed); }
    // r and s may be the same array
    static inline void regretMatch(const float* r, int nA, float* s) { float sum = 0; for (int a = 0; a < nA; a++) { s[a] = r[a] > 0 ? r[a] : 0; sum += s[a]; } if (sum > 0) { float inv = 1 / sum; for (int a = 0; a < nA; a++) s[a] *= inv; } else { float u = 1.0f / nA; for (int a = 0; a < nA; a++) s[a] = u; } }

    // The traverser's own-node loops run over every possible hand. Specialising the
    // action count lets the compiler unroll the small inner loop completely.
    template <int NA, int FOLD_A>
    void accumulatePost(const Ctx& cx, const u8* bk, const float* sig, float* acc, float* v, float* const* va, float foldVal) const {
        for (int k = 0; k < cx.nv; k++) {
            int o = bk[k] * NA; const float* sg = sig + o; float* ac = acc + o; float x = 0;
            for (int a = 0; a < NA; a++) x += sg[a] * (a == FOLD_A ? foldVal : va[a][k]);
            v[k] = x;
            for (int a = 0; a < NA; a++) ac[a] += (a == FOLD_A ? foldVal : va[a][k]) - x;
        }
    }
    template <int NA>
    void dispatchPost(const Ctx& cx, const u8* bk, const float* sig, float* acc, float* v, float* const* va, int foldA, float foldVal) const {
        switch (foldA) {
            case 0: accumulatePost<NA, 0>(cx, bk, sig, acc, v, va, foldVal); break;
            case 1: accumulatePost<NA, 1>(cx, bk, sig, acc, v, va, foldVal); break;
            case 2: accumulatePost<NA, 2>(cx, bk, sig, acc, v, va, foldVal); break;
            case 3: accumulatePost<NA, 3>(cx, bk, sig, acc, v, va, foldVal); break;
            case 4: accumulatePost<NA, 4>(cx, bk, sig, acc, v, va, foldVal); break;
            case 5: accumulatePost<NA, 5>(cx, bk, sig, acc, v, va, foldVal); break;
            default: accumulatePost<NA, -1>(cx, bk, sig, acc, v, va, foldVal); break;
        }
    }
    template <int NA, bool COLLECT, int FOLD_A>
    void accumulatePre(const Ctx& cx, const float* sig, float* acc, float* esum, float* cnt, float* v, float* const* va, float foldVal) const {
        for (int k = 0; k < cx.nv; k++) {
            int c = cx.vcls[k], o = c * NA; const float* sg = sig + o; float* ac = acc + o; float x = 0;
            for (int a = 0; a < NA; a++) x += sg[a] * (a == FOLD_A ? foldVal : va[a][k]);
            v[k] = x;
            for (int a = 0; a < NA; a++) ac[a] += (a == FOLD_A ? foldVal : va[a][k]) - x;
            cnt[c] += 1;
            if (COLLECT) { float* es = esum + o; for (int a = 0; a < NA; a++) es[a] += a == FOLD_A ? foldVal : va[a][k]; }
        }
    }
    template <int NA, bool COLLECT>
    void dispatchPre(const Ctx& cx, const float* sig, float* acc, float* esum, float* cnt, float* v, float* const* va, int foldA, float foldVal) const {
        switch (foldA) {
            case 0: accumulatePre<NA, COLLECT, 0>(cx, sig, acc, esum, cnt, v, va, foldVal); break;
            case 1: accumulatePre<NA, COLLECT, 1>(cx, sig, acc, esum, cnt, v, va, foldVal); break;
            case 2: accumulatePre<NA, COLLECT, 2>(cx, sig, acc, esum, cnt, v, va, foldVal); break;
            case 3: accumulatePre<NA, COLLECT, 3>(cx, sig, acc, esum, cnt, v, va, foldVal); break;
            case 4: accumulatePre<NA, COLLECT, 4>(cx, sig, acc, esum, cnt, v, va, foldVal); break;
            case 5: accumulatePre<NA, COLLECT, 5>(cx, sig, acc, esum, cnt, v, va, foldVal); break;
            default: accumulatePre<NA, COLLECT, -1>(cx, sig, acc, esum, cnt, v, va, foldVal); break;
        }
    }

    float* travPost(Ctx& cx, atomic<PNode*>* slot, const PS& s, const float* ante) {
        PAct acts[MAXA]; int nA = postActions(s, acts); int p = s.toAct, st = s.street, nb = st == 1 ? nbF : st == 2 ? nbT : nbR;
        // slot == nullptr: a node above could not be stored (memory limit), so nothing below it may be stored either;
        // a node made here would have no owner and could never be found or freed.
        PNode* nd = slot ? slot->load(memory_order_acquire) : nullptr;
        if (!nd && slot) { PNode* fresh = newPNode(nA, st); if (fresh) { PNode* exp = nullptr; if (slot->compare_exchange_strong(exp, fresh)) nd = fresh; else { dropPNode(fresh); nd = exp; } } }
        auto child = [&](int a, const PS& s2, int res) -> float* {
            if (res == 2) { int w = __builtin_ctz((u32)s2.alive); return constant(cx, foldWinValue(cx, cx.trav, w, s2.contrib, s2.dead, ante, true)); }
            if (res == 1) return showdown(cx, s2.contrib, s2.alive, s2.dead, ante, true);
            return travPost(cx, nd ? &nd->ch[a] : nullptr, s2, ante);   // no node: play on without storing
        };
        if (p == cx.trav) {
            if (!cx.gathered) gather(cx);
            float* v = cx.ar.get(cx.nv); float* sig = cx.ar.get((size_t)nb * nA); float* acc = cx.ar.get((size_t)nb * nA); size_t mark = cx.ar.top;
            if (nd) { for (int i = 0; i < nb * nA; i++) sig[i] = ldf(nd->reg + i); for (int b = 0; b < nb; b++) regretMatch(sig + b * nA, nA, sig + b * nA); } else for (int i = 0; i < nb * nA; i++) sig[i] = 1.0f / nA;
            const u8* bk = cx.vb[st - 1];
            float* va[MAXA]; int foldA = -1; float foldVal = -(s.contrib[p] + ante[p]);
            for (int a = 0; a < nA; a++) { if (acts[a].type == A_FOLD && !cfg.hasBonus && !cfg.icm) { va[a] = nullptr; foldA = a; continue; } PS s2 = s; int res = applyPost(s2, acts[a]); va[a] = child(a, s2, res); }
            memset(acc, 0, sizeof(float) * nb * nA);
            switch (nA) {
                case 1: dispatchPost<1>(cx, bk, sig, acc, v, va, foldA, foldVal); break;
                case 2: dispatchPost<2>(cx, bk, sig, acc, v, va, foldA, foldVal); break;
                case 3: dispatchPost<3>(cx, bk, sig, acc, v, va, foldA, foldVal); break;
                case 4: dispatchPost<4>(cx, bk, sig, acc, v, va, foldA, foldVal); break;
                case 5: dispatchPost<5>(cx, bk, sig, acc, v, va, foldA, foldVal); break;
                default: dispatchPost<6>(cx, bk, sig, acc, v, va, foldA, foldVal); break;
            }
            if (nd) { float w = cx.w; LockGuard lg(plock(nd)); for (int i = 0; i < nb * nA; i++) { float x = ldf(nd->reg + i); x += w * acc[i]; stf(nd->reg + i, x); } }
            cx.ar.top = mark; return v;
        }
        // another player: one sampled action for the hand he was dealt
        int b = cx.d->bk[st - 1][cx.d->hidx[p]]; float sg[MAXA]; if (nd) { for (int a = 0; a < nA; a++) sg[a] = ldf(nd->reg + b * nA + a); regretMatch(sg, nA, sg); } else for (int a = 0; a < nA; a++) sg[a] = 1.0f / nA;
        float u = cx.rng.unit(); int a = 0; for (; a < nA - 1; a++) { u -= sg[a]; if (u < 0) break; }
        PS s2 = s; int res = applyPost(s2, acts[a]); return child(a, s2, res);
    }
    float* enterFlop(Ctx& cx, PreNode& n) {
        if (!cx.d->havePost) dealPost(*cx.d);
        const PState& ps = n.st; PS s; memset(&s, 0, sizeof s); u16 alive = (u16)(((1 << N) - 1) & ~ps.folded);
        for (int j = 0; j < N; j++) { s.contrib[j] = ps.bet[j]; s.stack[j] = ps.stack[j]; }
        s.dead = ps.dead; s.alive = alive; s.allin = (u16)(ps.allin & alive); s.street = 1; s.cur = 0; s.lastInc = cfg.bb; s.need = (u16)(alive & ~s.allin); s.np = (int8_t)min(4, __builtin_popcount((u32)alive)); s.toAct = (int8_t)firstPost(s);
        return travPost(cx, &n.root, s, ps.ante);
    }
    void flushSlot(WSlot& sl) {
        int nA = sl.nA; float* R = &reg[off[sl.di]]; LockGuard lg(lockOf(sl.di));
        for (int c = 0; c < NC; c++) if (sl.cn[c] > 0) { float* r = R + c * nA; const float* d = sl.r + c * nA; for (int a = 0; a < nA; a++) { float x = ldf(r + a); x += d[a]; stf(r + a, x); } }
        if (sl.ev) { double* E = &evs[off[sl.di]]; double* En = &evn[(size_t)sl.di * NC]; for (int c = 0; c < NC; c++) if (sl.cn[c] > 0) { for (int a = 0; a < nA; a++) E[c * nA + a] += (double)sl.e[c * nA + a]; En[c] += (double)sl.cn[c]; } }
    }
    void flushAll(WBuf& B) { for (int si : B.used) { WSlot& sl = B.slot[si]; if (sl.di >= 0) { flushSlot(sl); sl.di = -1; } } B.used.clear(); B.since = 0; }
    float* travPre(Ctx& cx, int id) {
        PreNode& n = g.nodes[id]; const PState& s = n.st; int me = cx.trav;
        if (n.type == T_FOLDWIN) { int w = __builtin_ctz((u32)(((1 << N) - 1) & ~s.folded)); return constant(cx, foldWinValue(cx, me, w, s.bet, s.dead, s.ante, false)); }
        if (n.type == T_SHOW) return showdown(cx, s.bet, (u32)(((1 << N) - 1) & ~s.folded), s.dead, s.ante, true);
        if (n.type == T_FLOP) return enterFlop(cx, n);
        int p = n.player, nA = n.nA; float* R = &reg[off[n.di]]; NodeLock& L = lockOf(n.di);
        if (p == me) {
            float* v = cx.ar.get(cx.nv); float* sig = cx.ar.get(NC * nA); float* acc = cx.ar.get(NC * nA); float* esum = cx.ar.get(NC * nA); float* cnt = cx.ar.get(NC); size_t mark = cx.ar.top;
            for (int i = 0; i < NC * nA; i++) sig[i] = ldf(R + i);
            for (int c = 0; c < NC; c++) regretMatch(sig + c * nA, nA, sig + c * nA);
            float* va[MAXA]; int foldA = -1; float foldVal = -(s.bet[me] + s.ante[me]);
            for (int a = 0; a < nA; a++) { if (n.atype[a] == A_FOLD && !cfg.hasBonus && !cfg.icm) { va[a] = nullptr; foldA = a; } else va[a] = travPre(cx, n.child[a]); }
            memset(acc, 0, sizeof(float) * NC * nA); memset(cnt, 0, sizeof(float) * NC); if (cx.collect) memset(esum, 0, sizeof(float) * NC * nA);
            if (cx.collect) switch (nA) {
                case 1: dispatchPre<1, true>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
                case 2: dispatchPre<2, true>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
                case 3: dispatchPre<3, true>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
                case 4: dispatchPre<4, true>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
                case 5: dispatchPre<5, true>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
                default: dispatchPre<6, true>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
            } else switch (nA) {
                case 1: dispatchPre<1, false>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
                case 2: dispatchPre<2, false>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
                case 3: dispatchPre<3, false>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
                case 4: dispatchPre<4, false>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
                case 5: dispatchPre<5, false>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
                default: dispatchPre<6, false>(cx, sig, acc, esum, cnt, v, va, foldA, foldVal); break;
            }
            float w = cx.w;
            if (cx.wb) {   // several workers: keep the update here for now (see WBuf)
                WBuf& B = *cx.wb; int si = (int)(((u32)n.di * 2654435761u) >> (32 - WBuf::BITS)); WSlot& sl = B.slot[si];
                if (sl.di != n.di) { if (sl.di >= 0) flushSlot(sl); else B.used.push_back(si); sl.di = n.di; sl.nA = nA; sl.ev = false; memset(sl.r, 0, sizeof(float) * NC * nA); memset(sl.e, 0, sizeof(float) * NC * nA); memset(sl.cn, 0, sizeof(float) * NC); }
                for (int c = 0; c < NC; c++) if (cnt[c] > 0) { float* r = sl.r + c * nA; const float* ac = acc + c * nA; for (int a = 0; a < nA; a++) r[a] += w * ac[a]; sl.cn[c] += w * cnt[c]; }
                if (cx.collect) { sl.ev = true; for (int c = 0; c < NC; c++) if (cnt[c] > 0) for (int a = 0; a < nA; a++) sl.e[c * nA + a] += w * esum[c * nA + a]; }
                cx.ar.top = mark; return v;
            }
            LockGuard lg(L);
            for (int c = 0; c < NC; c++) if (cnt[c] > 0) { float* r = R + c * nA; const float* ac = acc + c * nA; for (int a = 0; a < nA; a++) { float x = ldf(r + a); x += w * ac[a]; stf(r + a, x); } }
            if (cx.collect) { double* E = &evs[off[n.di]]; double* En = &evn[(size_t)n.di * NC]; for (int c = 0; c < NC; c++) if (cnt[c] > 0) { for (int a = 0; a < nA; a++) E[c * nA + a] += (double)w * esum[c * nA + a]; En[c] += (double)w * cnt[c]; } }
            cx.ar.top = mark; return v;
        }
        int c = HCLS[cx.d->hidx[p]]; float sg[MAXA]; for (int a = 0; a < nA; a++) sg[a] = ldf(R + c * nA + a); regretMatch(sg, nA, sg);
        float u = cx.rng.unit(); int a = 0; for (; a < nA - 1; a++) { u -= sg[a]; if (u < 0) break; }
        return travPre(cx, n.child[a]);
    }
    void iteration(Ctx& cx, Deal& d, float w, bool collect) {
        // deal
        int deck[52]; for (int i = 0; i < 52; i++) deck[i] = i; int need = 5 + 2 * N;
        for (int i = 0; i < need; i++) { int j = i + (int)cx.rng.below(52 - i); swap(deck[i], deck[j]); }
        for (int i = 0; i < 5; i++) d.board[i] = deck[i];
        for (int p = 0; p < N; p++) { d.hole[p][0] = deck[5 + 2 * p]; d.hole[p][1] = deck[6 + 2 * p]; d.hidx[p] = HIDX[d.hole[p][0]][d.hole[p][1]]; }
        d.havePost = false; cx.d = &d; cx.w = w; cx.collect = collect;
        for (int t = 0; t < N; t++) {
            bool used[52] = {false}; for (int i = 0; i < 5; i++) used[d.board[i]] = true; for (int p = 0; p < N; p++) if (p != t) { used[d.hole[p][0]] = true; used[d.hole[p][1]] = true; }
            // Pairs of the sorted remaining deck are already in hand-index order, so this
            // gives exactly the old valid-hand list without scanning all 1,326 hands.
            int rest[52], nr = 0; for (int c = 0; c < 52; c++) if (!used[c]) rest[nr++] = c;
            int nv = 0;
            for (int i = 0; i < nr; i++) for (int j = i + 1; j < nr; j++) { int h = HIDX[rest[i]][rest[j]]; cx.vh[nv] = h; cx.vcls[nv] = (u8)HCLS[h]; nv++; }
            cx.nv = nv; cx.trav = t; cx.gathered = false; cx.ar.top = 0;
            travPre(cx, 0);
        }
    }

    // ---------------------------------------------------------------- average strategy (exact sweep of the preflop tree)
    void avgRec(int id, int p, const float* reach, float w) {
        PreNode& n = g.nodes[id]; if (n.type != T_DECIDE) return; int nA = n.nA;
        if (n.player != p) { for (int a = 0; a < nA; a++) avgRec(n.child[a], p, reach, w); return; }
        float* R = &reg[off[n.di]]; double* A = &avg[off[n.di]]; float sig[NC * MAXA];
        for (int i = 0; i < NC * nA; i++) sig[i] = ldf(R + i);
        for (int c = 0; c < NC; c++) regretMatch(sig + c * nA, nA, sig + c * nA);
        { LockGuard lg(lockOf(n.di)); for (int c = 0; c < NC; c++) { double r = (double)reach[c] * w; if (r > 0) for (int a = 0; a < nA; a++) A[c * nA + a] += r * sig[c * nA + a]; } }
        for (int a = 0; a < nA; a++) { if (n.atype[a] == A_FOLD) continue; float nr[NC]; float mx = 0; for (int c = 0; c < NC; c++) { nr[c] = reach[c] * sig[c * nA + a]; mx = max(mx, nr[c]); } if (mx > 1e-7f) avgRec(n.child[a], p, nr, w); }
    }
    void avgPass(float w) { float one[NC]; for (int c = 0; c < NC; c++) one[c] = 1; for (int p = 0; p < N; p++) avgRec(0, p, one, w); avgWeight += w; }

    // ---------------------------------------------------------------- looking one hand ahead (FGS)
    // Plain ICM turns the chips a hand leaves behind into prize money as if the tournament stopped there. With cfg.fgs
    // the next hand is played first: the blinds move on one seat and are posted again, everyone plays push-or-fold at
    // its equilibrium, and only then are the chips turned into money. Every way this hand can end is one future table;
    // each is solved once, before the main solve starts. Only for trees that end before the flop (push or fold, or no
    // betting after the flop), because only those have a list of endings that can be written down.
    unordered_map<u64, array<float, MAXN>> fgsTab; bool fgsReady = false; int fgsStates = 0; atomic<int> fgsDone{0}; mutable atomic<u64> fgsMiss{0}; string fgsNote;
    static const int FGS_MAX_STATES = 8000;
    // one worker, no timer: n deals of the usual solve
    void solveInline(u64 n) {
        unique_ptr<Ctx> cx(new Ctx); cx->rng.seed(cfg.seed * 7919 + 17); cx->ar.buf.resize((size_t)1 << 18); unique_ptr<Deal> d(new Deal); u64 every = avgEvery(), last = 0;
        for (u64 it = 0; it < n; it++) { iteration(*cx, *d, (float)((double)(it + 1) / 1000.0), false); if (it + 1 - last >= every) { avgPass((float)((double)(it + 1) / 1000.0)); last = it + 1; } }
        iters = n; if (last < n) avgPass((float)((double)n / 1000.0));
    }
    // what the hand is worth to every seat when all of them play the solved strategy: n dealt hands, played once each
    void rootFlow(u64 n, double* flow) {
        unique_ptr<Ctx> cx(new Ctx); cx->rng.seed(cfg.seed * 104729 + 5); unique_ptr<Deal> dp(new Deal); Deal& d = *dp; for (int j = 0; j < N; j++) flow[j] = 0;
        for (u64 it = 0; it < n; it++) {
            int deck[52]; for (int i = 0; i < 52; i++) deck[i] = i; int need = 5 + 2 * N; for (int i = 0; i < need; i++) { int j = i + (int)cx->rng.below(52 - i); swap(deck[i], deck[j]); }
            for (int p = 0; p < N; p++) { d.hole[p][0] = deck[5 + 2 * p]; d.hole[p][1] = deck[6 + 2 * p]; d.hidx[p] = HIDX[d.hole[p][0]][d.hole[p][1]]; }
            int id = 0;
            while (g.nodes[id].type == T_DECIDE) { const PreNode& nd = g.nodes[id]; int nA = nd.nA, c = HCLS[d.hidx[nd.player]]; const double* A = &avg[off[nd.di] + c * nA]; float sg[MAXA]; double s = 0; for (int a = 0; a < nA; a++) s += A[a];
                if (s > 0) for (int a = 0; a < nA; a++) sg[a] = (float)(A[a] / s); else regretMatch(&reg[off[nd.di] + c * nA], nA, sg);
                float u = cx->rng.unit(); int a = 0; for (; a < nA - 1; a++) { u -= sg[a]; if (u < 0) break; } id = nd.child[a]; }
            const PreNode& nd = g.nodes[id]; const PState& s = nd.st; u32 alive = (u32)(((1 << N) - 1) & ~s.folded);
            if (nd.type == T_FOLDWIN) { int w = __builtin_ctz(alive); for (int me = 0; me < N; me++) flow[me] += foldWinValue(*cx, me, w, s.bet, s.dead, s.ante, false); continue; }
            u32 r[MAXN]; int rk[MAXN]; for (int j = 0; j < N; j++) { rk[j] = -1; if (alive >> j & 1) { int h[7] = {deck[0], deck[1], deck[2], deck[3], deck[4], d.hole[j][0], d.hole[j][1]}; r[j] = evalCards(h, 7); } }
            for (int j = 0; j < N; j++) if (alive >> j & 1) { int below = 0; for (int i = 0; i < N; i++) if ((alive >> i & 1) && r[i] < r[j]) below++; rk[j] = 2 * below + 1; }
            for (int me = 0; me < N; me++) flow[me] += icmValue(*cx, me, s.bet, alive, s.dead, s.ante, rk, true);
        }
        for (int j = 0; j < N; j++) flow[j] /= (double)n;
    }
    // one ending -> what it is worth to every seat of this table, counted from the start of the hand like every other value
    void fgsOne(const EndState& e, array<float, MAXN>& v) const {
        double eq[MAXN]; endMoney(e, eq);
        // the seats still in, in next hand's order. The big blind moves on one seat: it goes to the first seat still in
        // counting from this hand's first seat, and that seat is the last one of the new table.
        int live[MAXN], nl = 0, b = -1; for (int j = 0; j < N && b < 0; j++) if (e.end[j] > 1e-4) b = j;
        if (b >= 0) for (int k = 1; k <= N; k++) { int j = (b + k) % N; if (e.end[j] > 1e-4) live[nl++] = j; }
        if (nl >= 2) {
            unique_ptr<Solver> sub(new Solver); Config& c = sub->cfg; c = cfg; c.N = nl; for (int i = 0; i < nl; i++) c.stack[i] = (float)e.end[live[i]];
            if ((int)c.payouts.size() > nl) c.payouts.resize(nl);   // the places below were taken by the seats that went out
            c.fgs = 0; c.pushFold = true; c.checkDown = false; c.straddle = false; c.hasBonus = false; c.threads = 1; c.maxSeconds = 0; c.seed = (e.key % 1000003ull) + 1;
            if (c.ko) { for (int i = 0; i < nl; i++) c.koHead[i] = cfg.koHead[live[i]]; c.koPool = (float)(cfg.koPool - e.paid); if (c.koPool <= 1e-6f) c.ko = false; }
            sub->log = [](const string&) {};
            if (sub->prepare(1, nullptr)) { u64 n = (u64)cfg.fgsDeals; double flow[MAXN]; sub->solveInline(n); sub->rootFlow(n, flow); for (int i = 0; i < nl; i++) eq[live[i]] += flow[i] / sub->icmScale; }
        }
        for (int j = 0; j < MAXN; j++) v[j] = j < N ? (float)((eq[j] - icmStart[j]) * icmScale) : 0;
    }
    // every ending of this hand, once each. False (with fgsNote set) when this tree cannot be handled. Needs the tree and icmPrepare().
    bool fgsList(vector<EndState>& st) {
        st.clear(); fgsNote.clear();
        if (g.nFlopTerm > 0) { fgsNote = "Looking a hand ahead needs a tree that ends before the flop: push or fold, or no betting after the flop. Solved with plain prize values."; return false; }
        unordered_map<u64, EndState> seen; bool tooMany = false;
        for (auto& n : g.nodes) { if (tooMany) break; const PState& s = n.st; u32 alive = (u32)(((1 << N) - 1) & ~s.folded); EndState e;
            if (n.type == T_FOLDWIN) { int rk[MAXN] = {0}; endOf(s.bet, alive, s.dead, s.ante, rk, false, e); seen.emplace(e.key, e); }
            else if (n.type == T_SHOW) {   // every way the hands can rank, ties included (from 7 hands up: no ties)
                int seat[MAXN], k = 0; for (int j = 0; j < N; j++) if (alive >> j & 1) seat[k++] = j; int lv[MAXN] = {0}, rk[MAXN];
                if (k <= 6) for (;;) { int used = 0; for (int i = 0; i < k; i++) used |= 1 << lv[i];
                    if (!(used & (used + 1))) { for (int j = 0; j < N; j++) rk[j] = -1; for (int i = 0; i < k; i++) rk[seat[i]] = 2 * lv[i] + 1; endOf(s.bet, alive, s.dead, s.ante, rk, true, e); seen.emplace(e.key, e); }
                    int i = 0; while (i < k && ++lv[i] == k) lv[i++] = 0; if (i == k) break; if ((int)seen.size() > FGS_MAX_STATES) { tooMany = true; break; } }
                else { int pm[MAXN]; for (int i = 0; i < k; i++) pm[i] = i; do { for (int j = 0; j < N; j++) rk[j] = -1; for (int i = 0; i < k; i++) rk[seat[i]] = 2 * pm[i] + 1; endOf(s.bet, alive, s.dead, s.ante, rk, true, e); seen.emplace(e.key, e); if ((int)seen.size() > FGS_MAX_STATES) { tooMany = true; break; } } while (next_permutation(pm, pm + k)); }
            } }
        if (tooMany) { fgsNote = "Looking a hand ahead: this tree can end in more than " + to_string(FGS_MAX_STATES) + " different ways, too many to solve one by one. Allow fewer callers or fewer raise sizes. Solved with plain prize values."; return false; }
        st.reserve(seen.size()); for (auto& kv : seen) st.push_back(kv.second); sort(st.begin(), st.end(), [](const EndState& a, const EndState& b) { return a.key < b.key; }); return true;
    }
    // list every ending and value each one
    bool fgsBuild(int threads) {
        fgsReady = false; fgsTab.clear(); fgsStates = 0; fgsDone = 0; fgsMiss = 0;
        if (!cfg.icm || cfg.fgs <= 0) return true;
        vector<EndState> st; if (!fgsList(st)) { log(fgsNote); return false; }
        fgsStates = (int)st.size(); vector<array<float, MAXN>> out(st.size());
        log("Looking one hand ahead: " + to_string(fgsStates) + " future tables to solve");
        runParallel(max(1, threads), (int)st.size(), [&](int i) { if (stopFlag.load()) return; fgsOne(st[i], out[i]); fgsDone.fetch_add(1); });
        if (stopFlag.load()) return false;
        fgsTab.reserve(st.size() * 2); for (size_t i = 0; i < st.size(); i++) fgsTab.emplace(st[i].key, out[i]); fgsReady = true; return true;
    }

    // ---------------------------------------------------------------- run
    void run(const function<void()>& tick) {
        if (cfg.icm && cfg.fgs > 0 && !fgsReady && fgsNote.empty()) fgsBuild(cfg.threads);
        int T = cfg.threads; auto t0 = chrono::steady_clock::now(); double base = elapsed; u64 it0 = iters.load(); quit = false;
        vector<thread> th;
        for (int t = 0; t < T; t++) th.emplace_back([&, t] {
            unique_ptr<Ctx> cx(new Ctx); cx->rng.seed(cfg.seed * 7919 + (u64)t * 104729 + iters.load() * 31 + 17); cx->ar.buf.resize((size_t)1 << 20); unique_ptr<Deal> d(new Deal);
            unique_ptr<WBuf> wb; if (T > 1) { wb.reset(new WBuf); cx->wb = wb.get(); }   // one worker writes straight to the tables, as before
            gateEnter();
            while (!quit.load(memory_order_relaxed) && !stopFlag.load(memory_order_relaxed)) {
                if (pauseFlag.load(memory_order_relaxed)) { if (wb) flushAll(*wb); gatePark(); }   // a checkpoint must hold every finished deal
                u64 it = iters.fetch_add(1, memory_order_relaxed); float w = (float)((double)(it + 1) / 1000.0); iteration(*cx, *d, w, true);
                if (wb && ++wb->since >= cfg.flushEvery) flushAll(*wb);
            }
            if (wb) flushAll(*wb);
            gateLeave();
        });
        u64 lastAvg = it0; double lastTick = 0;
        for (;;) {
            this_thread::sleep_for(chrono::milliseconds(50));
            double now = chrono::duration<double>(chrono::steady_clock::now() - t0).count(); elapsed = base + now; u64 it = iters.load();
            if (it - lastAvg >= avgEvery()) { avgPass((float)((double)it / 1000.0)); lastAvg = it; }
            if (now - lastTick > 1.0) { lastTick = now; if (tick) tick(); }
            if ((cfg.maxSeconds > 0 && elapsed >= cfg.maxSeconds) || (cfg.maxIters > 0 && (double)it >= cfg.maxIters) || stopFlag.load()) break;
        }
        quit = true; for (auto& t : th) t.join(); avgPass((float)((double)iters.load() / 1000.0));
        elapsed = base + chrono::duration<double>(chrono::steady_clock::now() - t0).count();
    }
    u64 avgEvery() const { return (u64)max(200.0, min(20000.0, (double)g.nDecide * 0.5)); }

    // ---------------------------------------------------------------- reading results
    void avgStrategy(int id, float* out /*NC*nA*/) const { const PreNode& n = g.nodes[id]; int nA = n.nA; const double* A = &avg[off[n.di]]; const float* R = &reg[off[n.di]]; LockGuard lg(lockOf(n.di));
        for (int c = 0; c < NC; c++) { double s = 0; for (int a = 0; a < nA; a++) s += A[c * nA + a]; if (s > 0) for (int a = 0; a < nA; a++) out[c * nA + a] = (float)(A[c * nA + a] / s); else regretMatch(R + c * nA, nA, out + c * nA); } }
    // a copy of one node's EV sums, safe to take while a solve is running
    void nodeEv(int id, double* E /*NC*nA*/, double* En /*NC*/) const { const PreNode& n = g.nodes[id]; LockGuard lg(lockOf(n.di)); memcpy(E, &evs[off[n.di]], sizeof(double) * NC * n.nA); memcpy(En, &evn[(size_t)n.di * NC], sizeof(double) * NC); }
    // how often each class of the acting player gets to this node by his own earlier choices
    void ownReach(int id, int p, float* reach) const { for (int c = 0; c < NC; c++) reach[c] = 1; vector<pair<int, int>> path; for (int x = id; g.nodes[x].parent >= 0; x = g.nodes[x].parent) path.push_back({g.nodes[x].parent, g.nodes[x].pact});
        vector<float> sg(NC * MAXA); for (auto it = path.rbegin(); it != path.rend(); ++it) { const PreNode& n = g.nodes[it->first]; if (n.player != p) continue; avgStrategy(it->first, sg.data()); for (int c = 0; c < NC; c++) reach[c] *= sg[c * n.nA + it->second]; } }
    // estimated gain per 100 hands (in big blinds) for each seat from switching single preflop decisions to the best-looking action
    void deviationGain(double* gain) const {
        for (int p = 0; p < N; p++) gain[p] = 0;
        function<void(int, vector<vector<float>>&, double)> rec = [&](int id, vector<vector<float>>& reach, double prob) {
            const PreNode& n = g.nodes[id]; if (n.type != T_DECIDE || prob < 1e-9) return; int nA = n.nA, p = n.player; vector<float> sg(NC * nA); avgStrategy(id, sg.data());
            vector<double> E(NC * MAXA), En(NC); nodeEv(id, E.data(), En.data()); double tot = 0, act[MAXA] = {0}, loss = 0;
            for (int c = 0; c < NC; c++) { double wgt = CLS_COMBOS[c] * reach[p][c]; tot += wgt; for (int a = 0; a < nA; a++) act[a] += wgt * sg[c * nA + a];
                if (En[c] > 0 && wgt > 0) { double best = -1e30, cur = 0; for (int a = 0; a < nA; a++) { double e = E[c * nA + a] / En[c]; best = max(best, e); cur += sg[c * nA + a] * e; } loss += wgt * (best - cur); } }
            if (tot <= 0) return; gain[p] += prob * loss / 1326.0 * 100.0;
            for (int a = 0; a < nA; a++) { double pa = act[a] / tot; if (pa < 1e-6) continue; vector<float> save = reach[p]; for (int c = 0; c < NC; c++) reach[p][c] *= sg[c * nA + a]; rec(n.child[a], reach, prob * pa); reach[p] = save; }
        };
        vector<vector<float>> reach(N, vector<float>(NC, 1.0f)); rec(0, reach, 1.0);
    }

    // ---------------------------------------------------------------- save / load
    void savePost(FILE* f, PNode* n) const { u8 has = n ? 1 : 0; fwrite(&has, 1, 1, f); if (!n) return; fwrite(&n->nA, 1, 1, f); fwrite(&n->street, 1, 1, f); int nb = n->street == 1 ? nbF : n->street == 2 ? nbT : nbR; fwrite(n->reg, sizeof(float), (size_t)nb * n->nA, f); for (int a = 0; a < n->nA; a++) savePost(f, n->ch[a].load()); }
    PNode* loadPost(FILE* f) { u8 has; if (fread(&has, 1, 1, f) != 1 || !has) return nullptr; u8 nA, st; if (fread(&nA, 1, 1, f) != 1 || fread(&st, 1, 1, f) != 1) return nullptr; PNode* n = newPNode(nA, st); int nb = st == 1 ? nbF : st == 2 ? nbT : nbR;
        if (!n) { fseek(f, (long)(sizeof(float) * nb * nA), SEEK_CUR); for (int a = 0; a < nA; a++) loadPost(f); return nullptr; }
        if (fread(n->reg, sizeof(float), (size_t)nb * nA, f) != (size_t)nb * nA) return n; for (int a = 0; a < nA; a++) n->ch[a].store(loadPost(f)); return n; }
    bool save(const string& path, const string& cfgJson, bool withPost) const {
        Paused hold(*this);   // every worker waits between two deals, so the file is one moment of the solve
        string tmp = path + ".tmp"; FILE* f = fopen(tmp.c_str(), "wb"); if (!f) return false;
        u32 magic = 0x50465332, len = (u32)cfgJson.size(); fwrite(&magic, 4, 1, f); fwrite(&len, 4, 1, f); fwrite(cfgJson.data(), 1, len, f);
        u64 it = iters.load(); double el = elapsed.load(); fwrite(&it, 8, 1, f); fwrite(&el, 8, 1, f); fwrite(&avgWeight, 8, 1, f); u64 n = reg.size(); fwrite(&n, 8, 1, f);
        fwrite(reg.data(), 4, n, f); fwrite(avg.data(), 8, n, f); fwrite(evs.data(), 8, n, f); fwrite(evn.data(), 8, evn.size(), f);
        u8 wp = withPost ? 1 : 0; fwrite(&wp, 1, 1, f); if (withPost) for (auto& nd : g.nodes) if (nd.type == T_FLOP) savePost(f, nd.root.load());
        fclose(f); remove(path.c_str()); return rename(tmp.c_str(), path.c_str()) == 0;
    }
    static bool readHeader(const string& path, string& cfgJson, u64& it, double& secs) { FILE* f = fopen(path.c_str(), "rb"); if (!f) return false; u32 magic, len; bool ok = fread(&magic, 4, 1, f) == 1 && magic == 0x50465332 && fread(&len, 4, 1, f) == 1 && len < (1u << 20);
        if (ok) { cfgJson.resize(len); ok = fread(&cfgJson[0], 1, len, f) == len && fread(&it, 8, 1, f) == 1 && fread(&secs, 8, 1, f) == 1; } fclose(f); return ok; }
    // call after prepare() with the config stored in the file
    bool load(const string& path) { FILE* f = fopen(path.c_str(), "rb"); if (!f) return false; u32 magic, len; if (fread(&magic, 4, 1, f) != 1 || magic != 0x50465332 || fread(&len, 4, 1, f) != 1) { fclose(f); return false; } fseek(f, len, SEEK_CUR);
        u64 it, n; double el = 0; bool ok = fread(&it, 8, 1, f) == 1 && fread(&el, 8, 1, f) == 1 && fread(&avgWeight, 8, 1, f) == 1 && fread(&n, 8, 1, f) == 1 && n == reg.size(); if (ok) elapsed = el;
        if (ok) ok = fread(reg.data(), 4, n, f) == n && fread(avg.data(), 8, n, f) == n && fread(evs.data(), 8, n, f) == n && fread(evn.data(), 8, evn.size(), f) == evn.size();
        if (ok) { iters = it; u8 wp = 0; if (fread(&wp, 1, 1, f) == 1 && wp) for (auto& nd : g.nodes) if (nd.type == T_FLOP) nd.root.store(loadPost(f)); }
        fclose(f); return ok; }
    void freePost(PNode* n) { if (!n) return; for (int a = 0; a < n->nA; a++) freePost(n->ch[a].load()); free(n->reg); free(n); }
    ~Solver() { for (auto& nd : g.nodes) if (nd.type == T_FLOP) freePost(nd.root.load()); }
};
static void initEngine() { static bool done = false; if (done) return; done = true; initCards(); initStrong(); initPerms(); }
