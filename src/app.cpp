// Preflop Solver desktop app: the engine plus a small local web server. The page in the browser is the user interface.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <direct.h>
typedef SOCKET sock_t;
#define CLOSESOCK closesocket
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <signal.h>
#include <sys/stat.h>
#include <dirent.h>
typedef int sock_t;
#define CLOSESOCK close
#define INVALID_SOCKET (-1)
#endif
#include <ctime>
#include "engine.h"
extern const char* PAGE_HTML;
#define APP_VERSION "v1.5"

// ---------------------------------------------------------------- files
static string baseDir = ".";
static string solvesDir() { return baseDir + "/solves"; }
static void makeDir(const string& p) {
#ifdef _WIN32
    _mkdir(p.c_str());
#else
    mkdir(p.c_str(), 0755);
#endif
}
static vector<string> listSolves() {
    vector<string> r;
#ifdef _WIN32
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((solvesDir() + "\\*.sol").c_str(), &fd); if (h != INVALID_HANDLE_VALUE) { do { r.push_back(fd.cFileName); } while (FindNextFileA(h, &fd)); FindClose(h); }
#else
    DIR* d = opendir(solvesDir().c_str()); if (d) { while (dirent* e = readdir(d)) { string n = e->d_name; if (n.size() > 4 && n.substr(n.size() - 4) == ".sol") r.push_back(n); } closedir(d); }
#endif
    sort(r.begin(), r.end()); return r;
}
static string safeName(const string& s) { string o; for (char c : s) { if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.') o += c; else if (c == ' ') o += '_'; } if (o.empty()) o = "solve"; if (o.size() > 60) o.resize(60); return o; }
static double physMemMB() {
#ifdef _WIN32
    MEMORYSTATUSEX m; m.dwLength = sizeof m; if (GlobalMemoryStatusEx(&m)) return (double)m.ullTotalPhys / 1048576.0; return 8192;
#else
    return (double)sysconf(_SC_PHYS_PAGES) * (double)sysconf(_SC_PAGE_SIZE) / 1048576.0;
#endif
}

// ---------------------------------------------------------------- the one solve the app holds
enum { ST_IDLE = 0, ST_PREP = 1, ST_RUN = 2, ST_READY = 3, ST_ERROR = 4 };
static unique_ptr<Solver> S; static string curCfg, curFile, curName, errMsg; static atomic<int> state{ST_IDLE}; static atomic<double> prepPct{0}; static thread runner; static mutex mu;
static double rateIt = 0, rateT = 0, rate = 0, lastSave = 0; static double gains[MAXN]; static double startElapsed = 0;
static mutex statMu;   // rate, gains and startElapsed are written by the solve thread and read by the page
static void setGains() { double g[MAXN] = {0}; S->deviationGain(g); lock_guard<mutex> lk(statMu); for (int p = 0; p < MAXN; p++) gains[p] = g[p]; }

static void joinRunner() { if (runner.joinable()) runner.join(); }
static atomic<bool> cancelReq{false};
static void stopSolve() { cancelReq = true; if (S) S->stopFlag = true; joinRunner(); cancelReq = false; if (S) S->stopFlag = false; }
static void runLoop() {
    rateIt = (double)S->iters.load(); rateT = S->elapsed; lastSave = S->elapsed; { lock_guard<mutex> lk(statMu); startElapsed = S->elapsed; } state = ST_RUN;
#ifdef _WIN32
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED); // a solve keeps the computer from going to sleep (the screen may still turn off)
#endif
    S->run([&] {
        double it = (double)S->iters.load(), t = S->elapsed; if (t - rateT >= 3) { { lock_guard<mutex> lk(statMu); rate = (it - rateIt) / (t - rateT); } rateIt = it; rateT = t; setGains(); }
        if (t - lastSave >= 600) { lastSave = t; S->save(curFile, curCfg, true); }
    });
    setGains(); S->save(curFile, curCfg, true); state = ST_READY;
#ifdef _WIN32
    SetThreadExecutionState(ES_CONTINUOUS); // finished: sleep is allowed again
#endif
}
static bool startNew(const string& body, string& err) {
    bool ok; JV j = parseJson(body, &ok); if (!ok || j.t != JV::OBJ) { err = "The setup could not be read."; return false; }
    stopSolve(); S.reset(new Solver); S->cfg = configFromJson(j); S->tablePath = baseDir + "/preflop_tables.bin"; S->log = [](const string&) {};
    curCfg = body; curName = j.str("name", "solve"); makeDir(solvesDir());
    string base = safeName(curName), file = solvesDir() + "/" + base + ".sol"; for (int k = 2; k < 1000; k++) { FILE* f = fopen(file.c_str(), "rb"); if (!f) break; fclose(f); file = solvesDir() + "/" + base + "_" + to_string(k) + ".sol"; }
    curFile = file; state = ST_PREP; prepPct = 0; { lock_guard<mutex> lk(statMu); for (int p = 0; p < MAXN; p++) gains[p] = 0; rate = 0; }
    S->g.maxNodes = 1500000;
    runner = thread([] { try { if (!S->prepare(S->cfg.threads, [](double p) { prepPct = p; })) { errMsg = "This tree is too big. Allow fewer callers or turn limps off."; state = ST_ERROR; return; } } catch (std::bad_alloc&) { errMsg = "The computer does not have enough memory for this tree. Allow fewer callers or turn limps off."; state = ST_ERROR; return; }
        if (cancelReq) { state = ST_IDLE; return; } runLoop(); });
    return true;
}
static bool loadFile(const string& file, string& err) {
    string cj; u64 it; double secs; string path = solvesDir() + "/" + safeName(file); if (!Solver::readHeader(path, cj, it, secs)) { err = "That file could not be opened."; return false; }
    stopSolve(); S.reset(new Solver); S->cfg = configFromJson(parseJson(cj)); S->tablePath = baseDir + "/preflop_tables.bin"; S->log = [](const string&) {}; S->cfg.memLimitMB = max(S->cfg.memLimitMB, physMemMB() * 0.6);
    curCfg = cj; curFile = path; curName = parseJson(cj).str("name", file); state = ST_PREP; prepPct = 0;
    if (!S->prepare(S->cfg.threads, [](double p) { prepPct = p; }) || !S->load(path)) { err = "That file does not match this version of the solver."; S.reset(); state = ST_IDLE; return false; }
    setGains(); { lock_guard<mutex> lk(statMu); rate = 0; } state = ST_READY; return true;
}

// ---------------------------------------------------------------- JSON for the page
static string num(double v, int dp = 3) { char b[48]; snprintf(b, sizeof b, "%.*f", dp, v); return b; }
static string actLabel(const Game&, const PreNode& n, int a) { char b[48]; int t = n.atype[a];
    if (t == A_FOLD) return "Fold"; if (t == A_CHECK) return "Check"; if (t == A_CALL) { if (n.st.nRaises == 0) return "Limp"; snprintf(b, sizeof b, "Call %g", round(n.ato[a] * 100) / 100); return b; }
    if (t == A_ALLIN) { snprintf(b, sizeof b, "All-in %g", round(n.ato[a] * 100) / 100); return b; } snprintf(b, sizeof b, "Raise %g", round(n.ato[a] * 100) / 100); return b; }
static string nodeJson(int id) {
    if (!S || id < 0 || id >= (int)S->g.nodes.size()) return "{\"error\":\"no node\"}";
    Game& g = S->g; PreNode& n = g.nodes[id]; int N = g.N; string o = "{\"id\":" + to_string(id) + ",\"type\":" + to_string(n.type);
    float pot = n.st.dead; for (int p = 0; p < N; p++) pot += n.st.bet[p]; o += ",\"pot\":" + num(pot, 2);
    o += ",\"seats\":["; for (int p = 0; p < N; p++) { o += p ? "," : ""; o += "{\"pos\":\"" + g.names[p] + "\",\"bet\":" + num(n.st.bet[p], 2) + ",\"stack\":" + num(n.st.stack[p], 2) + ",\"ante\":" + num(n.st.ante[p], 2) + ",\"state\":\"" + ((n.st.folded >> p & 1) ? "fold" : (n.st.allin >> p & 1) ? "allin" : "in") + "\"}"; } o += "]";
    vector<int> chain; for (int x = id; x >= 0; x = g.nodes[x].parent) chain.push_back(x); reverse(chain.begin(), chain.end());
    o += ",\"path\":["; for (size_t i = 0; i + 1 < chain.size(); i++) { PreNode& pn = g.nodes[chain[i]]; o += i ? "," : ""; o += "{\"id\":" + to_string(chain[i]) + ",\"seat\":" + to_string(pn.player) + ",\"pos\":\"" + g.names[pn.player] + "\",\"label\":\"" + actLabel(g, pn, g.nodes[chain[i + 1]].pact) + "\",\"t\":" + to_string(pn.atype[g.nodes[chain[i + 1]].pact]) + "}"; } o += "]";
    if (n.type != T_DECIDE) { o += ",\"alive\":["; bool first = true; for (int p = 0; p < N; p++) if (!(n.st.folded >> p & 1)) { o += first ? "" : ","; o += "\"" + g.names[p] + "\""; first = false; } return o + "]}"; }
    int nA = n.nA, p = n.player; vector<float> sg(NC * nA), reach(NC); S->avgStrategy(id, sg.data()); S->ownReach(id, p, reach.data());
    vector<double> E(NC * MAXA), En(NC); S->nodeEv(id, E.data(), En.data()); double tot = 0, act[MAXA] = {0};
    for (int c = 0; c < NC; c++) { double w = CLS_COMBOS[c] * reach[c]; tot += w; for (int a = 0; a < nA; a++) act[a] += w * sg[c * nA + a]; }
    o += ",\"seat\":" + to_string(p) + ",\"pos\":\"" + g.names[p] + "\",\"toCall\":" + num(n.st.cur - n.st.bet[p], 2) + ",\"rangePct\":" + num(100 * tot / 1326, 2) + ",\"actions\":[";
    for (int a = 0; a < nA; a++) { o += a ? "," : ""; o += "{\"label\":\"" + actLabel(g, n, a) + "\",\"t\":" + to_string(n.atype[a]) + ",\"to\":" + num(n.ato[a], 2) + ",\"child\":" + to_string(n.child[a]) + ",\"ctype\":" + to_string(g.nodes[n.child[a]].type) + ",\"freq\":" + num(tot > 0 ? act[a] / tot : 0, 4) + ",\"combos\":" + num(act[a], 1) + "}"; }
    o += "],\"reach\":["; for (int c = 0; c < NC; c++) { o += c ? "," : ""; o += num(reach[c], 4); }
    o += "],\"strat\":["; for (int i = 0; i < NC * nA; i++) { o += i ? "," : ""; o += num(sg[i], 4); }
    o += "],\"ev\":["; for (int c = 0; c < NC; c++) for (int a = 0; a < nA; a++) { o += (c + a) ? "," : ""; o += En[c] > 0 ? num(E[c * nA + a] / En[c], 3) : "null"; }
    return o + "]}";
}
// every decision that comes up at least 1 time in 5,000, most frequent first: how often it comes up and what the seat does there
struct OvRow { int id; double cu, range, f[MAXA]; };
static void ovWalk(int id, vector<vector<float>>& reach, double cu, vector<OvRow>& out) {
    PreNode& n = S->g.nodes[id]; if (n.type != T_DECIDE || cu < 2e-4 || out.size() > 20000) return; int nA = n.nA, p = n.player;
    vector<float> sg(NC * nA); S->avgStrategy(id, sg.data()); OvRow r; r.id = id; r.cu = cu; double tot = 0, act[MAXA] = {0};
    for (int c = 0; c < NC; c++) { double w = CLS_COMBOS[c] * reach[p][c]; tot += w; for (int a = 0; a < nA; a++) act[a] += w * sg[c * nA + a]; }
    r.range = tot / 1326.0; for (int a = 0; a < nA; a++) r.f[a] = tot > 0 ? act[a] / tot : 0; out.push_back(r);
    vector<float> keep = reach[p];
    for (int a = 0; a < nA; a++) { if (r.f[a] < 1e-4) continue; for (int c = 0; c < NC; c++) reach[p][c] = keep[c] * sg[c * nA + a]; ovWalk(n.child[a], reach, cu * r.f[a], out); }
    reach[p] = keep;
}
static string overviewJson() {
    if (!S) return "[]"; Game& g = S->g; vector<vector<float>> reach(g.N, vector<float>(NC, 1.0f)); vector<OvRow> rows; ovWalk(0, reach, 1.0, rows);
    stable_sort(rows.begin(), rows.end(), [](const OvRow& a, const OvRow& b) { return a.cu > b.cu; }); if (rows.size() > 400) rows.resize(400);
    string o = "[";
    for (size_t k = 0; k < rows.size(); k++) { OvRow& r = rows[k]; PreNode& n = g.nodes[r.id]; o += k ? "," : ""; o += "{\"id\":" + to_string(r.id) + ",\"seat\":" + to_string(n.player) + ",\"pos\":\"" + g.names[n.player] + "\",\"cu\":" + num(r.cu, 5) + ",\"range\":" + num(r.range, 4) + ",\"line\":[";
        vector<int> chain; for (int x = r.id; x >= 0; x = g.nodes[x].parent) chain.push_back(x); reverse(chain.begin(), chain.end());
        for (size_t i = 0; i + 1 < chain.size(); i++) { PreNode& pn = g.nodes[chain[i]]; int a = g.nodes[chain[i + 1]].pact; o += i ? "," : ""; o += "{\"pos\":\"" + g.names[pn.player] + "\",\"label\":\"" + actLabel(g, pn, a) + "\",\"t\":" + to_string(pn.atype[a]) + "}"; }
        o += "],\"acts\":["; for (int a = 0; a < n.nA; a++) { o += a ? "," : ""; o += "{\"label\":\"" + actLabel(g, n, a) + "\",\"t\":" + to_string(n.atype[a]) + ",\"f\":" + num(r.f[a], 4) + "}"; } o += "]}"; }
    return o + "]";
}
static string statusJson() {
    string o = "{\"state\":" + to_string(state.load()) + ",\"version\":\"" APP_VERSION "\",\"prep\":" + num(prepPct.load(), 3);
    if (state == ST_ERROR) o += ",\"error\":\"" + jesc(errMsg) + "\"";
    if (S && (state == ST_RUN || state == ST_READY)) { double mx = 0, rate, startElapsed; { lock_guard<mutex> lk(statMu); for (int p = 0; p < S->N; p++) mx = max(mx, gains[p]); rate = ::rate; startElapsed = ::startElapsed; }
        o += ",\"name\":\"" + jesc(curName) + "\",\"file\":\"" + jesc(curFile.substr(curFile.find_last_of("/\\") + 1)) + "\",\"deals\":" + num((double)S->iters.load(), 0) + ",\"elapsed\":" + num(S->elapsed, 1) + ",\"started\":" + num(startElapsed, 1) + ",\"maxSeconds\":" + num(S->cfg.maxSeconds, 0) + ",\"rate\":" + num(rate, 0)
            + ",\"memMB\":" + num(S->postBytes.load() / 1048576.0 + S->reg.size() * 20.0 / 1048576.0, 1) + ",\"memFull\":" + (S->memFull.load() ? "true" : "false") + ",\"gain\":" + num(mx, 3) + ",\"fgsTables\":" + to_string(S->fgsStates) + ",\"fgsDone\":" + to_string(S->fgsDone.load()) + ",\"fgsReady\":" + (S->fgsReady ? "true" : "false") + ",\"fgsNote\":\"" + jesc(S->fgsNote) + "\",\"players\":" + to_string(S->N) + ",\"decisions\":" + to_string(S->g.nDecide) + ",\"config\":" + curCfg;
        if (S->cfg.icm) { o += ",\"prize\":["; for (int p = 0; p < S->N; p++) { o += p ? "," : ""; o += num(S->icmStart[p] * S->icmScale, 2); } o += "]"; } }
    return o + "}";
}
static string estimateJson(const string& body) {
    bool ok; JV j = parseJson(body, &ok); if (!ok) return "{\"error\":\"bad setup\"}"; Game g; g.cfg = configFromJson(j); g.maxNodes = 1500000; g.buildTree();
    size_t cells = 0; int np[MAXN + 1] = {0}; for (auto& n : g.nodes) { if (n.type == T_DECIDE) cells += (size_t)NC * n.nA; if (n.type == T_FLOP) np[__builtin_popcount((u32)(((1 << g.N) - 1) & ~n.st.folded))]++; }
    string o = "{\"tooBig\":" + string(g.tooBig ? "true" : "false") + ",\"decisions\":" + to_string(g.nDecide) + ",\"flops\":" + to_string(g.nFlopTerm) + ",\"preMB\":" + num(cells * 20.0 / 1048576.0 + g.nodes.size() * sizeof(PreNode) / 1048576.0, 1) + ",\"byPlayers\":[";
    for (int k = 2; k <= g.N; k++) { o += k > 2 ? "," : ""; o += to_string(np[k]); } o += "]";
    if (g.cfg.icm) { double eq[MAXN], tot = tourneyStart(g.cfg, eq); if (g.cfg.fgs && !g.tooBig && g.nDecide <= 100000) { unique_ptr<Solver> q(new Solver); q->cfg = g.cfg; q->N = g.cfg.N; q->g.buildTree(); q->icmPrepare(); vector<Solver::EndState> st; if (q->fgsList(st)) o += ",\"fgsTables\":" + to_string(st.size()); else o += ",\"fgsNote\":\"" + jesc(q->fgsNote) + "\""; }
        o += ",\"icm\":["; for (int p = 0; p < g.N; p++) { o += p ? "," : ""; o += num(100 * eq[p] / tot, 2); } o += "]"; }
    return o + "}";
}
static string listJson() {
    string o = "["; bool first = true; for (auto& f : listSolves()) { string cj; u64 it; double secs; if (!Solver::readHeader(solvesDir() + "/" + f, cj, it, secs)) continue; JV j = parseJson(cj);
        o += first ? "" : ","; first = false; o += "{\"file\":\"" + jesc(f) + "\",\"name\":\"" + jesc(j.str("name", f)) + "\",\"players\":" + to_string((int)j.num("players", 6)) + ",\"stack\":" + num(j.num("stack", 100), 0) + ",\"deals\":" + num((double)it, 0) + ",\"secs\":" + num(secs, 0) + ",\"config\":" + cj + "}"; }
    return o + "]";
}

// ---------------------------------------------------------------- tiny HTTP server
static void sendAll(sock_t s, const char* d, size_t n) { while (n) { int k = (int)::send(s, d, (int)(n > (1u << 20) ? (1u << 20) : n), 0); if (k <= 0) return; d += k; n -= k; } }
static void respond(sock_t s, int code, const char* type, const string& body) {
    char h[400]; snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n", code, code < 300 ? "OK" : "Error", type, body.size());
    sendAll(s, h, strlen(h)); sendAll(s, body.data(), body.size());
}
static bool readReq(sock_t s, string& method, string& path, string& body) {
    string buf; char tmp[65536]; size_t he = string::npos;
    while ((he = buf.find("\r\n\r\n")) == string::npos) { int k = (int)::recv(s, tmp, sizeof tmp, 0); if (k <= 0) return false; buf.append(tmp, k); if (buf.size() > (1u << 20)) return false; }
    size_t sp1 = buf.find(' '), sp2 = buf.find(' ', sp1 + 1); if (sp1 == string::npos || sp2 == string::npos) return false;
    method = buf.substr(0, sp1); path = buf.substr(sp1 + 1, sp2 - sp1 - 1);
    string head = buf.substr(0, he); for (auto& c : head) c = (char)tolower((unsigned char)c);
    size_t cl = head.find("content-length:"), len = 0; if (cl != string::npos) len = (size_t)atoll(head.c_str() + cl + 15);
    body = buf.substr(he + 4); while (body.size() < len) { int k = (int)::recv(s, tmp, sizeof tmp, 0); if (k <= 0) return false; body.append(tmp, k); }
    return true;
}
static sock_t listenOn(int port) {
    sock_t ls = ::socket(AF_INET, SOCK_STREAM, 0); if (ls == INVALID_SOCKET) return INVALID_SOCKET;
#ifndef _WIN32
    int one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char*)&one, sizeof one);
#endif
    sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((unsigned short)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::bind(ls, (sockaddr*)&a, sizeof a) != 0 || ::listen(ls, 16) != 0) { CLOSESOCK(ls); return INVALID_SOCKET; }
    return ls;
}
static string qp(const string& path, const string& key) { size_t q = path.find('?'); if (q == string::npos) return ""; string s = path.substr(q + 1); size_t i = 0;
    while (i < s.size()) { size_t e = s.find('&', i); if (e == string::npos) e = s.size(); string kv = s.substr(i, e - i); size_t eq = kv.find('='); if (eq != string::npos && kv.substr(0, eq) == key) { string v = kv.substr(eq + 1), o; for (size_t k = 0; k < v.size(); k++) { if (v[k] == '%' && k + 2 < v.size()) { o += (char)strtol(v.substr(k + 1, 2).c_str(), nullptr, 16); k += 2; } else o += v[k] == '+' ? ' ' : v[k]; } return o; } i = e + 1; }
    return ""; }
static string readFile(const string& p) { FILE* f = fopen(p.c_str(), "rb"); if (!f) return ""; string s; char b[65536]; size_t k; while ((k = fread(b, 1, sizeof b, f)) > 0) s.append(b, k); fclose(f); return s; }

int main(int argc, char** argv) {
    initEngine();
#ifdef _WIN32
    WSADATA wd; WSAStartup(MAKEWORD(2, 2), &wd);
    { char b[MAX_PATH]; GetModuleFileNameA(NULL, b, MAX_PATH); string p = b; size_t k = p.find_last_of("\\/"); if (k != string::npos) baseDir = p.substr(0, k); }
#else
    signal(SIGPIPE, SIG_IGN);
    { char b[4096]; ssize_t k = readlink("/proc/self/exe", b, sizeof b - 1); if (k > 0) { string p(b, k); size_t s = p.find_last_of('/'); if (s != string::npos) baseDir = p.substr(0, s); } }
#endif
    bool browser = true; int port = 8778; string devPage;
    for (int i = 1; i < argc; i++) { string a = argv[i]; if (a == "--no-browser") browser = false; else if (a == "--port" && i + 1 < argc) port = atoi(argv[++i]); else if (a == "--dev" && i + 1 < argc) devPage = argv[++i]; else if (a == "--dir" && i + 1 < argc) baseDir = argv[++i]; }
    sock_t ls = INVALID_SOCKET; int base = port; for (int k = 0; k < 20 && ls == INVALID_SOCKET; k++) { port = base + k; ls = listenOn(port); }
    if (ls == INVALID_SOCKET) { fprintf(stderr, "Could not open a local port for the app.\n"); return 1; }
    int cores = (int)max(1u, thread::hardware_concurrency()); double memMB = floor(physMemMB());
    string url = "http://localhost:" + to_string(port) + "/";
    printf("Preflop Solver " APP_VERSION " is running.\n\n  Open in your browser:  %s\n\n  %d cores, %.0f MB of memory.\n  Keep this window open while a solve runs. Close it to quit.\n  Solves are saved in the \"solves\" folder next to this program.\n", url.c_str(), cores, memMB); fflush(stdout);
#ifdef _WIN32
    if (browser) ShellExecuteA(NULL, "open", url.c_str(), NULL, NULL, SW_SHOWNORMAL);
#endif
    makeDir(solvesDir());
    for (;;) {
        sock_t c = ::accept(ls, nullptr, nullptr); if (c == INVALID_SOCKET) continue;
        string method, path, body;
        if (readReq(c, method, path, body)) {
            string r = path.substr(0, path.find('?')), err;
            try {
                if (r == "/" || r == "/index.html") { string page = devPage.empty() ? string(PAGE_HTML) : readFile(devPage); char b[96]; snprintf(b, sizeof b, "{\"cores\":%d,\"memMB\":%.0f}", cores, memMB); size_t at = page.find("/*NATIVE_INFO*/null"); if (at != string::npos) page.replace(at, 19, b); respond(c, 200, "text/html; charset=utf-8", page); }
                else if (r == "/status") respond(c, 200, "application/json", statusJson());
                else if (r == "/estimate") respond(c, 200, "application/json", estimateJson(body));
                else if (r == "/node") { if (state == ST_RUN || state == ST_READY) respond(c, 200, "application/json", nodeJson(atoi(qp(path, "id").c_str()))); else respond(c, 200, "application/json", "{\"error\":\"nothing loaded\"}"); }
                else if (r == "/start") { if (startNew(body, err)) respond(c, 200, "text/plain", "ok"); else respond(c, 400, "text/plain", err); }
                else if (r == "/stop") { stopSolve(); respond(c, 200, "text/plain", "ok"); }
                else if (r == "/overview") { if (state == ST_RUN || state == ST_READY) respond(c, 200, "application/json", overviewJson()); else respond(c, 200, "application/json", "[]"); }
                else if (r == "/list") respond(c, 200, "application/json", listJson());
                else if (r == "/load") { if (loadFile(qp(path, "file"), err)) respond(c, 200, "text/plain", "ok"); else respond(c, 400, "text/plain", err); }
                else if (r == "/resume") { if (S && state == ST_READY) { joinRunner(); double secs = atof(qp(path, "secs").c_str()); S->cfg.maxSeconds = secs > 0 ? S->elapsed + secs : 0; S->cfg.maxIters = 0; int th = atoi(qp(path, "threads").c_str()); if (th > 0) S->cfg.threads = th; state = ST_RUN; runner = thread(runLoop); respond(c, 200, "text/plain", "ok"); } else respond(c, 400, "text/plain", "Open a saved solve first."); }
                else if (r == "/delete") { string f = safeName(qp(path, "file")); string full = solvesDir() + "/" + f; if (S && curFile == full) { stopSolve(); S.reset(); state = ST_IDLE; } remove(full.c_str()); respond(c, 200, "text/plain", "ok"); }
                else if (r == "/close") { stopSolve(); S.reset(); state = ST_IDLE; respond(c, 200, "text/plain", "ok"); }
                else respond(c, 404, "text/plain", "not found");
            } catch (std::bad_alloc&) { respond(c, 500, "text/plain", "The computer ran out of memory for this tree.");
            } catch (std::exception& e) { respond(c, 500, "text/plain", e.what()); }
        }
        CLOSESOCK(c);
    }
}
