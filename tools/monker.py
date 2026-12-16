# Reads a MonkerViewer range folder. File name = the actions so far, one code per seat in order:
# 0 fold, 1 call, 3 all-in, anything else a raise. Each file: hand, then "frequency;EV" (EV in 1/2000 of a big blind).
import os, sys, json
RANKS = "23456789TJQKA"
def cls_index(name):
    a, b = RANKS.index(name[0]), RANKS.index(name[1])
    hi, lo = max(a, b), min(a, b)
    if hi == lo: return hi * 13 + hi
    return hi * 13 + lo if name.endswith('s') else lo * 13 + hi
def letter(code): return 'F' if code == '0' else 'C' if code == '1' else 'A' if code == '3' else 'R'
def load(folder):
    """returns {path_letters: {action_letter: (freq[169], ev_bb[169])}} keyed by the path BEFORE the action"""
    nodes = {}
    for fn in os.listdir(folder):
        if not fn.endswith('.rng'): continue
        codes = fn[:-4].split('.')
        path = ''.join(letter(c) for c in codes[:-1]); act = letter(codes[-1])
        lines = open(os.path.join(folder, fn)).read().split('\n')
        freq = [0.0] * 169; ev = [0.0] * 169
        for i in range(0, len(lines) - 1, 2):
            if not lines[i].strip(): continue
            parts = lines[i + 1].strip().split(';'); f = parts[0]; e = parts[1] if len(parts) > 1 and parts[1] else '0'
            k = cls_index(lines[i].strip()); freq[k] = float(f); ev[k] = float(e) / 2000.0
        nodes.setdefault(path, {})[act] = (freq, ev)
    # The files hold range weights (the chance of getting here times the chance of the action),
    # so the actions at a node add up to the reach of each hand. Turn them into strategies.
    for acts in nodes.values():
        tot = [sum(acts[x][0][k] for x in acts) for k in range(169)]
        for x in acts:
            f = acts[x][0]
            for k in range(169): f[k] = f[k] / tot[k] if tot[k] > 1e-9 else 0.0
    return nodes
if __name__ == '__main__':
    n = load(sys.argv[1]); print(len(n), 'decision points')
    combos = [0] * 169
    for a in range(13):
        for b in range(13): combos[max(a, b) * 13 + min(a, b) if a >= b else a * 13 + b] = 0
    for p in ['', 'F', 'FF', 'FFF', 'FFFF', 'R', 'RF', 'RFFFF', 'RFFR', 'RFFRFFA']:
        if p not in n: print(p, 'missing'); continue
        acts = n[p]; tot = [sum(acts[a][0][k] for a in acts) for k in range(169)]
        print(repr(p), sorted(acts.keys()), 'per-hand sum min %.3f max %.3f' % (min(tot), max(tot)))
