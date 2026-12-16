#!/usr/bin/env python3
# Live test of the desktop app over its own web interface: start, read results while it solves, let it end by
# itself, continue, stop, continue, stop, load, close. usage: http_stress.py <app binary> <folder with preflop_tables.bin> [port]
# Run it on a -fsanitize=thread build to look for data races between the page's requests and the solve.
import json, subprocess, sys, time, urllib.request
app, folder = sys.argv[1], sys.argv[2]; port = int(sys.argv[3]) if len(sys.argv) > 3 else 8791
log = open(folder + "/app_stress.log", "w")
p = subprocess.Popen([app, "--no-browser", "--port", str(port), "--dir", folder], stdout=log, stderr=subprocess.STDOUT)
base = "http://127.0.0.1:%d" % port
def call(path, body=None):
    with urllib.request.urlopen(urllib.request.Request(base + path, data=body.encode() if body is not None else None), timeout=120) as r: return r.read().decode()
def status(): return json.loads(call("/status"))
def poll(seconds, want=None):
    t = time.time() + seconds; n = 0; s = status()
    while time.time() < t:
        s = status()
        if s["state"] in (2, 3):
            for node in (0, 1, 2, 5):
                j = json.loads(call("/node?id=%d" % node)); n += 1
                if "strat" in j: assert all(0 <= x <= 1.0001 for x in j["strat"]), "strategy out of range"
        if want is not None and s["state"] == want: break
        time.sleep(0.05)
    return s, n
bad = 0
def check(name, ok, extra=""):
    global bad; print("%-58s %s %s" % (name, "ok" if ok else "BAD", extra)); bad += 0 if ok else 1
try:
    for _ in range(100):
        try: status(); break
        except Exception: time.sleep(0.1)
    cfg = {"name": "stress", "players": 3, "stack": 50, "threads": 4, "maxSeconds": 6}
    call("/start", json.dumps(cfg)); s, n1 = poll(120, want=3)
    check("solve ran and ended by itself", s["state"] == 3 and s["deals"] > 0, "%d deals, %d result reads meanwhile" % (s["deals"], n1)); d1 = s["deals"]
    call("/resume?secs=5&threads=4"); s, n2 = poll(120, want=3)
    check("continue after it ended by itself adds deals", s["state"] == 3 and s["deals"] > d1 + 10, "%d -> %d deals" % (d1, s["deals"])); d2 = s["deals"]
    call("/resume?secs=600&threads=4"); poll(3); call("/stop"); s = status()
    check("stop while solving", s["state"] == 3 and s["deals"] > d2, "%d deals" % s["deals"]); d3 = s["deals"]
    call("/resume?secs=600&threads=4"); poll(3); call("/stop"); s = status()
    check("continue after a stop adds deals", s["state"] == 3 and s["deals"] > d3, "%d deals" % s["deals"]); d4 = s["deals"]; f = s["file"]
    call("/close"); call("/load?file=" + f); s = status()
    check("saved file loads with the same deal count", s["state"] == 3 and s["deals"] == d4, "%d deals" % s["deals"])
    j = json.loads(call("/node?id=0")); check("loaded results readable", "strat" in j and abs(sum(a["freq"] for a in j["actions"]) - 1) < 0.01)
    call("/resume?secs=3&threads=2"); s, _ = poll(120, want=3); check("continue a loaded solve", s["deals"] > d4, "%d deals" % s["deals"])
    call("/delete?file=" + f); call("/close")
finally:
    p.terminate(); p.wait(); log.close()
races = open(folder + "/app_stress.log").read().count("WARNING: ThreadSanitizer")
print("ThreadSanitizer reports in the app log: %d" % races)
sys.exit(1 if bad or races else 0)
