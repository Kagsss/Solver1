# compares two dumps (reference first) node by node: action shares and share of hands played differently
import sys, json
combos=[6 if a==b else (4 if a>b else 12) for a in range(13) for b in range(13)]
A={}; B={}
def labels(n):   # raises are R, S, T from the smallest size up
    out=[]; k=0
    for x in n['acts']:
        if x[0]==3: out.append("RST"[min(k,2)]); k+=1
        else: out.append("FXCRA"[x[0]])
    return out
for l in open(sys.argv[1]): d=json.loads(l); A[d['path']]=d
for l in open(sys.argv[2]): d=json.loads(l); B[d['path']]=d
def reach(D,path,seat):
    r=[1.0]*169
    for i in range(len(path)):
        n=D[path[:i]]
        if n['seat']!=seat: continue
        nA=len(n['acts']); a=labels(n).index(path[i]); r=[r[k]*n['strat'][k*nA+a] for k in range(169)]
    return r
def freqs(n,path,D):
    nA=len(n['acts']); r=reach(D,path,n['seat']); tot=sum(combos[k]*r[k] for k in range(169))
    return [sum(combos[k]*r[k]*n['strat'][k*nA+i] for k in range(169))/tot if tot>0 else 0 for i in range(nA)]
# how often a spot comes up: the reference's share for every action on the way there
def comes_up(path):
    w=1.0
    for i in range(len(path)):
        n=A[path[:i]]; w*=freqs(n,path[:i],A)[labels(n).index(path[i])]
    return w
wsum=0; wdiff=0
worst=0; print("%-8s %-5s %-30s %-30s %s"%("line","seat","reference","solver","hands differ"))
for path in sorted(A,key=lambda p:(len(p),p)):
    a=A[path]; b=B[path]; nA=len(a['acts']); r=reach(A,path,a['seat']); tot=sum(combos[k]*r[k] for k in range(169))
    if tot/1326<0.02: continue
    fa=[sum(combos[k]*r[k]*a['strat'][k*nA+i] for k in range(169))/tot for i in range(nA)]
    fb=[sum(combos[k]*r[k]*b['strat'][k*nA+i] for k in range(169))/tot for i in range(nA)]
    diff=sum(combos[k]*r[k]*sum(abs(a['strat'][k*nA+i]-b['strat'][k*nA+i]) for i in range(nA))/2 for k in range(169))/tot; worst=max(worst,diff)
    cu=comes_up(path); wsum+=cu; wdiff+=cu*diff
    lab=labels(a)
    print("%-8s %-5d %-30s %-30s %5.1f%%"%(path or '(start)',a['seat'],' '.join('%s %4.1f'%(lab[i],100*fa[i]) for i in range(nA)),' '.join('%s %4.1f'%(lab[i],100*fb[i]) for i in range(nA)),100*diff))
print("largest difference in any spot: %.1f%% of hands"%(100*worst))
print("weighted by how often each spot comes up: %.1f%% of hands played differently"%(100*wdiff/wsum if wsum>0 else 0))
