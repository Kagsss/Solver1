import sys, json, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import monker
R="23456789TJQKA"
def name(c):
    a,b=c//13,c%13
    return R[a]+R[a] if a==b else (R[a]+R[b]+'s' if a>b else R[b]+R[a]+'o')
M=monker.load(sys.argv[1]); mine={}
for l in open(sys.argv[2]): d=json.loads(l); mine[d['path']]=d
path=sys.argv[3]; d=mine[path]; L="FXCRA"; acts=[L[a[0]] for a in d['acts']]; nA=len(acts)
print(path, d['pos'], acts)
for act in acts:
    if act not in M[path]: continue
    i=acts.index(act); rows=[]
    for c in range(169):
        m=M[path][act][0][c]; e=d['strat'][c*nA+i]; rows.append((e-m,name(c),m,e,M[path][act][1][c],d['ev'][c*nA+i]))
    rows.sort()
    print(' action',act,'| Monker more:',' '.join('%s(%.0f/%.0f)'%(r[1],100*r[2],100*r[3]) for r in rows[:14]))
    print('          | solver more:',' '.join('%s(%.0f/%.0f)'%(r[1],100*r[2],100*r[3]) for r in rows[-10:]))
# EV comparison for a few hands
if len(sys.argv)>4:
    for h in sys.argv[4].split(','):
        c=[k for k in range(169) if name(k)==h][0]
        print(h,'EV Monker',{a:round(M[path][a][1][c],2) for a in M[path]},'solver',{acts[i]:round(d['ev'][c*nA+i],2) for i in range(nA)})
