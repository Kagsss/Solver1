# first-in frequencies by seat from one or more dumps: rfi.py label=dump.jsonl ...
import sys, json
combos=[6 if a==b else (4 if a>b else 12) for a in range(13) for b in range(13)]
rows={}
for arg in sys.argv[1:]:
    label,fn=arg.split('=',1); nodes={}
    for l in open(fn):
        d=json.loads(l)
        if set(d['path'])<=set('F'): nodes[len(d['path'])]=d
    out=[]
    for k in sorted(nodes):
        d=nodes[k]; nA=len(d['acts']); f=0
        for i,a in enumerate(d['acts']):
            if a[0] in (2,3,4): f+=sum(combos[c]*d['strat'][c*nA+i] for c in range(169))/1326
        out.append((d['pos'],100*f))
    rows[label]=out
labels=list(rows); print("%-22s"%"plays first in (%)"+' '.join("%6s"%p for p,_ in rows[labels[0]]))
for l in labels: print("%-22s"%l+' '.join("%6.1f"%f for _,f in rows[l]))
