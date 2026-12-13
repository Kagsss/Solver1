import sys, json
RANKS="23456789TJQKA"
def cls_index(name):
    a,b=RANKS.index(name[0]),RANKS.index(name[1]); hi,lo=max(a,b),min(a,b)
    return hi*13+hi if hi==lo else (hi*13+lo if name.endswith('s') else lo*13+hi)
combos=[6 if a==b else (4 if a>b else 12) for a in range(13) for b in range(13)]
ref={}
for l in open(sys.argv[1]):
    n,j,c=l.split(); ref[cls_index(n)]=(float(j),float(c))
nodes={}
for l in open(sys.argv[2]):
    d=json.loads(l); nodes[d['path']]=d
def freq(d,t):
    nA=len(d['acts']); idx=[i for i,a in enumerate(d['acts']) if a[0]==t]
    return [d['strat'][k*nA+idx[0]] if idx else 0.0 for k in range(169)]
jam=freq(nodes[''],4); call=freq(nodes['A'],2)
tj=sum(combos[k]*jam[k] for k in range(169))/1326; tc=sum(combos[k]*call[k] for k in range(169))/1326
rj=sum(combos[k]*ref[k][0] for k in range(169))/1326; rc=sum(combos[k]*ref[k][1] for k in range(169))/1326
dj=sum(combos[k]*abs(jam[k]-ref[k][0]) for k in range(169))/1326; dc=sum(combos[k]*abs(call[k]-ref[k][1]) for k in range(169))/1326
print("jam: solver %.1f%%  reference %.1f%%  hands different %.1f%%"%(100*tj,100*rj,100*dj))
print("call: solver %.1f%%  reference %.1f%%  hands different %.1f%%"%(100*tc,100*rc,100*dc))
