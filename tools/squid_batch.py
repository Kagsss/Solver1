#!/usr/bin/env python3
# Solves every state of a vanilla squid game on a Linux machine, many solves side by side, and builds one
# chart browser page per squid size.
#
#   python3 tools/squid_batch.py run --squid 3 5 10 --hands 200000000 --jobs 12 --threads 4 --out results
#   python3 tools/squid_batch.py browser --out results          (rebuild the pages from what is finished)
#
# A state is "which seats already hold a squid". With 6 players there are 57 of them per squid size.
# Finished states are skipped when the command is run again, so a stopped batch can be carried on.
# Each solve's big file is deleted once its charts are written, unless --keep-solves is given.
import argparse, base64, json, os, subprocess, sys, time, threading
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DETAIL = {"quick": (8, 12, 2), "standard": (12, 20, 3), "detailed": (16, 30, 3)}
NAMES = {2: ["SB", "BB"], 3: ["BTN", "SB", "BB"], 4: ["CO", "BTN", "SB", "BB"], 5: ["HJ", "CO", "BTN", "SB", "BB"], 6: ["UTG", "HJ", "CO", "BTN", "SB", "BB"],
         7: ["UTG", "LJ", "HJ", "CO", "BTN", "SB", "BB"], 8: ["UTG", "UTG1", "LJ", "HJ", "CO", "BTN", "SB", "BB"], 9: ["UTG", "UTG1", "UTG2", "LJ", "HJ", "CO", "BTN", "SB", "BB"]}

def fmt(x): return ("%g" % x)
def states(n, left):
    out = []
    for mask in range(1 << n):
        m = n - bin(mask).count("1")          # players still without a squid
        if m >= 2 and (not left or (m - 1) in left): out.append(mask)
    return sorted(out, key=lambda k: (bin(k).count("1"), k))

def build(out):
    exe = os.path.join(out, "pre")
    src = os.path.join(ROOT, "src", "main.cpp")
    if not os.path.exists(exe) or os.path.getmtime(exe) < max(os.path.getmtime(os.path.join(ROOT, "src", f)) for f in os.listdir(os.path.join(ROOT, "src"))):
        print("building the solver..."); subprocess.check_call(["g++", "-O3", "-march=native", "-std=c++17", "-pthread", "-Wno-array-bounds", src, "-o", exe])
    return exe

def run(a):
    out = os.path.abspath(a.out); os.makedirs(out, exist_ok=True); exe = build(out); n = a.players; ft, rv, ss = DETAIL[a.detail]
    if not os.path.exists(os.path.join(out, "preflop_tables.bin")):          # built once, before the solves start side by side
        print("building the strength tables (once)..."); json.dump({"players": n, "stack": a.stack, "threads": a.threads * a.jobs, "maxIters": 1000}, open(os.path.join(out, "_warm.json"), "w"))
        subprocess.check_call([exe, "solve", "_warm.json", "_warm.sol"], cwd=out, stdout=subprocess.DEVNULL); os.remove(os.path.join(out, "_warm.sol"))
    try: ram = os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES") / 1e6
    except Exception: ram = 16000
    mem = int(ram * 0.8 / a.jobs); todo = []
    for X in a.squid:
        d = os.path.join(out, "charts", fmt(X)); os.makedirs(d, exist_ok=True)
        for mask in states(n, a.left):
            if not os.path.exists(os.path.join(d, "%d.json" % mask)): todo.append((X, mask))
    total = sum(len(states(n, a.left)) for _ in a.squid); done = [total - len(todo)]; t0 = time.time(); lock = threading.Lock()
    print("%d solves in all, %d already finished, %d to run: %d at a time, %d threads each, memory limit %d MB each" % (total, done[0], len(todo), a.jobs, a.threads, mem))
    def one(job):
        X, mask = job; have = [mask >> i & 1 for i in range(n)]; tag = "squid%s_%d" % (fmt(X), mask); who = " ".join(NAMES[n][i] for i in range(n) if have[i]) or "start"
        cfg = {"name": "%d-max %sbb squid %s, %s" % (n, fmt(a.stack), fmt(X), who), "players": n, "stack": a.stack, "limpMode": 2, "maxCallers": 9, "jamBelow": 100000, "openSize": a.open, "rakePct": a.rake, "rakeCap": a.rake_cap,
               "flopTurnGroups": ft, "riverGroups": rv, "strongSplit": ss, "squidGame": {"value": X, "have": have}, "threads": a.threads, "memLimitMB": mem, "seed": 1000 + mask}
        if a.hands: cfg["maxIters"] = a.hands
        if a.minutes: cfg["maxSeconds"] = int(a.minutes * 60)
        json.dump(cfg, open(os.path.join(out, tag + ".json"), "w")); sol = tag + ".sol"
        r = subprocess.run([exe, "solve", tag + ".json", sol], cwd=out, stdout=open(os.path.join(out, tag + ".log"), "w"), stderr=subprocess.STDOUT)
        ok = r.returncode == 0 and os.path.exists(os.path.join(out, sol))
        if ok:
            tmp = os.path.join(out, "charts", fmt(X), "%d.tmp" % mask)
            r = subprocess.run([exe, "charts", sol, cfg["name"]], cwd=out, stdout=open(tmp, "w"), stderr=subprocess.DEVNULL); ok = r.returncode == 0 and os.path.getsize(tmp) > 1000
            if ok: os.replace(tmp, tmp[:-4] + ".json")
            if ok and not a.keep_solves: os.remove(os.path.join(out, sol))
        with lock:
            done[0] += 1; el = time.time() - t0; ran = done[0] - (total - len(todo)); left = (len(todo) - ran) * el / max(1, ran)
            line = "%s  %d of %d  %s  %s  about %.1f hours left" % (time.strftime("%H:%M"), done[0], total, cfg["name"], "ok" if ok else "FAILED (see %s.log)" % tag, left / 3600)
            print(line, flush=True); open(os.path.join(out, "progress.txt"), "a").write(line + "\n")
    with ThreadPoolExecutor(a.jobs) as ex: list(ex.map(one, todo))
    browser(a)

def pack(ch):                        # one state's chart data, numbers packed as bytes so the page stays small
    sp = {}
    for k, d in ch["spots"].items(): sp[k] = {"l": d["line"], "a": [[x["t"], x["label"]] for x in d["acts"]], "d": base64.b64encode(bytes(d["reach"] + d["strat"])).decode()}
    return {"t": ch["title"], "n": ch["note"], "s": sp}

PAGE = r'''<!DOCTYPE html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>__TITLE__</title><style>
body{background:#101826;margin:0;padding:12px;font:14px system-ui,Segoe UI,Arial,sans-serif;color:#e8edf4}.top{max-width:760px;margin:0 auto 14px}.top h1{font-size:19px;margin:0 0 2px}.top .sub{color:#9fb0c6;font-size:12.5px}
.top .lb{font-size:11px;color:#9fb0c6;margin:12px 0 4px}.top .cs{display:flex;gap:6px;flex-wrap:wrap}.top .sb{padding:7px 12px;border-radius:5px;background:#1c2738;border:1px solid #2b3a52;color:#e8edf4;min-height:34px;cursor:pointer;font:inherit}
.top .sb.on{background:#4caf6a;border-color:#4caf6a;color:#10210f;font-weight:600}.top .st{margin-top:8px;color:#9fb0c6}.top .st b{color:#e8edf4}hr{border:0;border-top:1px solid #26334a;max-width:760px;margin:14px auto}</style></head><body>
<div class="top"><h1>__TITLE__</h1><div class="sub">__SUB__</div><div class="lb">Tap every seat that already has a squid this round</div><div class="cs" id="hv"></div><div class="st" id="st"></div></div><hr><div id="r"></div>
<script>const SEATS=__SEATS__,ALL=__DATA__;__APP__
let mask=0;const N=SEATS.length;
function unpack(p){const sp={};for(const k in p.s){const d=p.s[k],b=atob(d.d),nA=d.a.length,reach=[],strat=[];for(let i=0;i<169;i++)reach.push(b.charCodeAt(i));for(let i=0;i<169*nA;i++)strat.push(b.charCodeAt(169+i));sp[k]={line:d.l,acts:d.a.map(x=>({t:x[0],label:x[1]})),reach,strat}}return{title:p.t,note:p.n,seats:SEATS,spots:sp}}
function show(){document.getElementById("hv").innerHTML=SEATS.map((p,i)=>'<button class="sb'+(mask>>i&1?" on":"")+'" data-i="'+i+'">'+p+"</button>").join("");let h=0;for(let i=0;i<N;i++)h+=mask>>i&1;const left=N-1-h,p=ALL[mask];
 document.getElementById("st").innerHTML=left<1?"The round is over: only one player is left without a squid.":"<b>"+left+" squid"+(left==1?"":"s")+" left</b>, "+(N-h)+" players still without one."+(p?"":" This state is not in this batch.");
 const r=document.getElementById("r");if(p)chartsApp(r,unpack(p));else r.innerHTML=""}
document.getElementById("hv").onclick=e=>{const b=e.target.closest(".sb");if(b){mask^=1<<+b.dataset.i;show()}};show()</script></body></html>'''

def browser(a):
    out = os.path.abspath(a.out); src = open(os.path.join(ROOT, "ui", "index.html")).read(); i = src.index("function chartsApp(root,CH){"); j = src.index("// reads the spots the charts need"); app = src[i:j].rstrip()
    base = os.path.join(out, "charts")
    for X in sorted(os.listdir(base), key=float) if os.path.isdir(base) else []:
        data = {}; seats = None
        for f in os.listdir(os.path.join(base, X)):
            if f.endswith(".json"): ch = json.load(open(os.path.join(base, X, f))); seats = ch["seats"]; data[int(f[:-5])] = pack(ch)
        if not data: continue
        n = len(seats); title = "%d-max squid %s bb" % (n, X); sub = "%d of %d states solved. Vanilla squid: one each, the last player without one pays everybody." % (len(data), len(states(n, None)))
        page = PAGE.replace("__TITLE__", title).replace("__SUB__", sub).replace("__SEATS__", json.dumps(seats)).replace("__DATA__", json.dumps(data, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")).replace("__APP__", app)
        name = os.path.join(out, "Squid %s bb charts.html" % X); open(name, "w").write(page); print("wrote %s (%.1f MB, %d states)" % (name, len(page) / 1e6, len(data)))

if __name__ == "__main__":
    ap = argparse.ArgumentParser(); sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run"); r.add_argument("--squid", type=float, nargs="+", required=True); r.add_argument("--hands", type=int, default=0); r.add_argument("--minutes", type=float, default=0)
    r.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) // 4)); r.add_argument("--threads", type=int, default=4); r.add_argument("--out", default="results"); r.add_argument("--players", type=int, default=6)
    r.add_argument("--stack", type=float, default=100); r.add_argument("--open", type=float, default=2); r.add_argument("--rake", type=float, default=5); r.add_argument("--rake-cap", type=float, default=0.6)
    r.add_argument("--detail", choices=list(DETAIL), default="standard"); r.add_argument("--left", type=int, nargs="*", help="only states with this many squids left (default: all)"); r.add_argument("--keep-solves", action="store_true")
    b = sub.add_parser("browser"); b.add_argument("--out", default="results")
    a = ap.parse_args()
    if a.cmd == "run":
        if not a.hands and not a.minutes: sys.exit("give --hands or --minutes for each solve")
        run(a)
    else: browser(a)
