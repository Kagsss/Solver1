# starts each big preset in the running app for a short time and reports speed, memory and that it saves and reopens
import json, time, urllib.request, sys
B='http://localhost:8790'
def post(path, body=b''): return urllib.request.urlopen(urllib.request.Request(B+path, data=body, method='POST'), timeout=600).read().decode()
def get(path): return json.loads(urllib.request.urlopen(B+path, timeout=600).read().decode())
base=dict(stack=100,sb=0.5,bb=1,rakePct=5,rakeCap=0.6,noFlopNoDrop=1,flopTurnGroups=12,riverGroups=20,strongSplit=3,threads=2,memLimitMB=4000,maxSeconds=0)
tests=[('6-max cash, everyone can call',dict(players=6,limpMode=1),100),('6-max BB ante, limps for everyone',dict(players=6,limpMode=2,anteType=2,ante=1,maxCallers=3),100),
       ('6-max straddle',dict(players=6,limpMode=1,straddle=1,maxCallers=3),60),('9-max',dict(players=9,limpMode=1,maxCallers=2,coldCallMask=192),60),('6-max squid 5bb, limps for everyone',dict(players=6,limpMode=2,maxCallers=3,squid=dict(value=5,have=[0,1,0,0,1,0])),60)]
for name,extra,secs in tests:
    c=dict(base); c.update(extra); c['name']=name; est=json.loads(post('/estimate',json.dumps(c).encode()))
    post('/start',json.dumps(c).encode()); t0=time.time()
    while time.time()-t0<secs: time.sleep(5)
    s=get('/status'); root=get('/node?id=0'); post('/stop'); s2=get('/status')
    lst=[x for x in get('/list') if x['name']==name]; post('/load?file='+lst[0]['file']); r2=get('/node?id=0')
    print("%-36s decisions %6d  flops %5d  tree %4.0f MB | after %3ds: %7d hands, %5d/s, memory %5.0f MB, gain %.2f | first seat: %s | saved+reopened: %s"%(name,est['decisions'],est['flops'],est['preMB'],secs,int(s['deals']),int(s['rate']),s['memMB'],s['gain'],' '.join('%s %.0f%%'%(a['label'],100*a['freq']) for a in root['actions']), 'ok' if abs(r2['actions'][0]['freq']-get('/node?id=0')['actions'][0]['freq'])<1e-9 and s2['state']==3 else 'PROBLEM'))
    sys.stdout.flush()
