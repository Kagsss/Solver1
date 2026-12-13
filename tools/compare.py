# Compares a solver dump (pre dump file.sol) with the Monker pack, spot by spot.
# usage: compare.py <monker folder> <dump.jsonl> [max path length]
import sys, json, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import monker
L = "FXCRA"
combos = [0] * 169
for a in range(13):
    for b in range(13):
        combos[a * 13 + b] = 6 if a == b else (4 if a > b else 12)
maxlen = int(sys.argv[3]) if len(sys.argv) > 3 else 99
if sys.argv[1].endswith('.jsonl'):   # compare two runs of this solver: the first plays the part of the pack
    M = {}
    for line in open(sys.argv[1]):
        d = json.loads(line); nA = len(d['acts'])
        M[d['path']] = {"FXCRA"[a[0]]: ([d['strat'][k * nA + i] for k in range(169)], [d['ev'][k * nA + i] for k in range(169)]) for i, a in enumerate(d['acts'])}
else: M = monker.load(sys.argv[1])
mine = {}
for line in open(sys.argv[2]):
    d = json.loads(line); mine[d['path']] = d
def mreach(path, seat):
    r = [1.0] * 169
    for i in range(len(path)):
        pre = path[:i]
        if pre in mine and mine[pre]['seat'] == seat and pre in M and path[i] in M[pre]:
            f = M[pre][path[i]][0]; r = [r[k] * f[k] for k in range(169)]
    return r
def mprob(path):
    p = 1.0
    for i in range(len(path)):
        pre = path[:i]
        if pre not in M or pre not in mine or path[i] not in M[pre]: return 0.0
        r = mreach(pre, mine[pre]['seat']); tot = sum(combos[k] * r[k] for k in range(169))
        if tot <= 0: return 0.0
        p *= sum(combos[k] * r[k] * M[pre][path[i]][0][k] for k in range(169)) / tot
    return p
rows = []; wsum = 0; werr = 0; whand = 0; wev = 0; wevn = 0
for path in sorted(mine, key=lambda p: (len(p), p)):
    if len(path) > maxlen or path not in M: continue
    d = mine[path]; acts = [L[a[0]] for a in d['acts']]; nA = len(acts); macts = M[path]
    letters = sorted(set(acts) | set(macts.keys()), key=lambda x: "FXCRA".index(x))
    rm = mreach(path, d['seat']); rme = d['reach']; totm = sum(combos[k] * rm[k] for k in range(169)); tote = sum(combos[k] * rme[k] for k in range(169))
    if totm <= 1e-9: continue
    fm = {}; fe = {}
    for x in letters:
        fm[x] = sum(combos[k] * rm[k] * macts[x][0][k] for k in range(169)) / totm if x in macts else 0.0
        fe[x] = (sum(combos[k] * rme[k] * d['strat'][k * nA + acts.index(x)] for k in range(169)) / tote if tote > 0 else 0.0) if x in acts else 0.0
    # share of hands (in Monker's range for the spot) played differently
    diff = 0.0
    for k in range(169):
        w = combos[k] * rm[k]
        if w <= 0: continue
        dk = 0.0
        for x in letters:
            a = macts[x][0][k] if x in macts else 0.0; b = d['strat'][k * nA + acts.index(x)] if x in acts else 0.0
            dk += abs(a - b)
        diff += w * dk / 2
    diff /= totm; prob = mprob(path); err = sum(abs(fm[x] - fe[x]) for x in letters) / 2
    rows.append((path, d['pos'], prob, letters, fm, fe, diff, 100 * totm / 1326, 100 * tote / 1326))
    wsum += prob; werr += prob * err; whand += prob * diff
print("%-9s %-4s %7s  %-34s %-34s %s" % ("line", "seat", "freq", "reference" if sys.argv[1].endswith(".jsonl") else "Monker", "this solver", "hands differ"))
for path, pos, prob, letters, fm, fe, diff, rgm, rge in rows:
    if prob < float(os.environ.get('MINP', '0.002')): continue
    print("%-9s %-4s %6.2f%%  %-34s %-34s %5.1f%%" % (path or '(open)', pos, 100 * prob, ' '.join('%s %4.1f' % (x, 100 * fm[x]) for x in letters), ' '.join('%s %4.1f' % (x, 100 * fe[x]) for x in letters), 100 * diff))
print("\n%d spots compared. Weighted by how often each spot comes up: action frequencies differ by %.1f points on average; %.1f%% of hands are played differently." % (len(rows), 100 * werr / max(wsum, 1e-9), 100 * whand / max(wsum, 1e-9)))
