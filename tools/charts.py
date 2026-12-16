# Makes one self-contained page of range charts from a dump (pre dump file.sol 6 > file.jsonl).
# usage: python3 tools/charts.py file.jsonl out.html "Title" "note under the title"
import sys, json, html
R = "23456789TJQKA"; COL = {0: "#3a4658", 1: "#4caf6a", 2: "#4caf6a", 3: "#e2a336", 4: "#d9534f"}; NAME = {0: "Fold", 1: "Check", 2: "Call", 3: "Raise to", 4: "All-in"}
D = {}
for l in open(sys.argv[1]):
    d = json.loads(l); D[d["path"]] = d
combos = lambda a, b: 6 if a == b else (4 if a > b else 12)
def label(a): return NAME[a[0]] + (" %g" % a[1] if a[0] == 3 else "")
def line_words(path):
    names = []; p = ""
    for ch in path:
        n = D[p]; t = {"F": 0, "X": 1, "C": 2, "R": 3, "A": 4}[ch]; a = [x for x in n["acts"] if x[0] == t][0]
        if t != 0: names.append(n["pos"] + " " + {1: "checks", 2: "limps" if a[1] <= 1.0 and "R" not in p and "A" not in p else "calls", 3: "raises to %g" % a[1], 4: "all-in"}[t])
        p += ch
    return ", ".join(names) if names else "Folded to"
def chart(path):
    n = D[path]; acts = n["acts"]; nA = len(acts); order = sorted(range(nA), key=lambda i: (-acts[i][0], -i)); tot = 0; fr = [0.0] * nA; cells = ""
    for i in range(13):
        for j in range(13):
            a, b = 12 - i, 12 - j; c = a * 13 + b; nm = R[a] * 2 if i == j else (R[a] + R[b] + "s" if i < j else R[b] + R[a] + "o")
            w = n["reach"][c] * combos(a, b); tot += w; x = 0; stops = []
            for k in order:
                f = n["strat"][c * nA + k]; fr[k] += w * f
                if f > 0.0005: stops.append("%s %.1f%% %.1f%%" % (COL[acts[k][0]], 100 * x, 100 * (x + f))); x += f
            h = 100 * min(1, n["reach"][c])
            cells += '<div class="c"><div class="f" style="height:%.0f%%;background:linear-gradient(to right,%s)"></div><span>%s</span></div>' % (h, ",".join(stops) if stops else "#222,#222", nm)
    title = line_words(path); title = (title + " " + n["pos"]) if title == "Folded to" else (title + " · " + n["pos"] + " to act")
    rows = "".join('<span><i style="background:%s"></i>%s %.1f%%</span>' % (COL[acts[k][0]], label(acts[k]), 100 * fr[k] / tot if tot else 0) for k in order)
    return '<div class="card"><h3>%s</h3><div class="g">%s</div><div class="lg">%s</div></div>' % (html.escape(title), cells, rows)
want = ["", "F", "FF", "FFF", "FFFF", "FFFFC", "C", "FFC", "FFFC", "FFFCC", "FFFR", "FFFRF", "FFR", "FFRF"]
body = "".join(chart(p) for p in want if p in D)
page = '''<!DOCTYPE html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>%s</title><style>
body{background:#101826;color:#e8edf4;font:14px system-ui,Segoe UI,Arial,sans-serif;margin:0;padding:18px}h1{font-size:20px;margin:0 0 6px}p{color:#9fb0c6;max-width:900px;margin:0 0 16px;line-height:1.45}
.wrap{display:grid;grid-template-columns:repeat(auto-fill,minmax(330px,1fr));gap:16px}.card{background:#172133;border:1px solid #26334a;border-radius:8px;padding:12px}h3{font-size:14px;margin:0 0 8px}
.g{display:grid;grid-template-columns:repeat(13,1fr);gap:1px;background:#0b111c;border:1px solid #0b111c}.c{position:relative;aspect-ratio:1;background:#222b3a;overflow:hidden}.c .f{position:absolute;left:0;right:0;bottom:0}
.c span{position:absolute;left:2px;top:1px;font-size:9.5px;color:#fff;text-shadow:0 0 2px #000,0 1px 1px #000}.lg{display:flex;flex-wrap:wrap;gap:10px;margin-top:8px;font-size:12.5px}.lg i{display:inline-block;width:10px;height:10px;border-radius:2px;margin-right:5px}
</style></head><body><h1>%s</h1><p>%s</p><div class="wrap">%s</div></body></html>''' % (html.escape(sys.argv[3]), html.escape(sys.argv[3]), html.escape(sys.argv[4]), body)
open(sys.argv[2], "w").write(page); print("charts:", sum(1 for p in want if p in D))
