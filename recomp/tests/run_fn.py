"""Supervisor for difftest_fn.py: restarts after a hang or crash, recording the function it happened in.
Every finished function's result is one JSON line in OUT (nothing is lost on a crash):
  [index, function, [[mode, verdict, detail], ...]]
usage: run_fn.py EXE discovered.json OBJ_DIR trials max_functions seed timeout_s OUT   (FNSHARD=k/N: every N-th function)"""
import sys, os, subprocess, json, time
here = os.path.dirname(os.path.abspath(__file__))
args, limit, out = sys.argv[1:7], int(sys.argv[7]), sys.argv[8]
prog, log = out + '.progress', out + '.log'
start = 0
if os.path.exists(out):      # an interrupted run continues (delete OUT to start over)
    lines = [l for p in (out, log) if os.path.exists(p) for l in open(p, errors='replace').read().splitlines()]
    done = {}
    for l in lines:
        l = l[2:] if l.startswith('R [') else l
        try: r = json.loads(l)
        except ValueError: continue
        if isinstance(r, list) and len(r) == 3: done[r[0]] = l
    with open(out + '.tmp', 'w') as o: o.writelines(done[i] + '\n' for i in sorted(done))
    os.replace(out + '.tmp', out)
    start = max(done, default=-1) + 1
with open(out, 'a') as o:
    while True:
        if os.path.exists(prog): os.remove(prog)
        with open(log, 'w') as lf:
            p = subprocess.Popen([sys.executable, '-u', os.path.join(here, 'difftest_fn.py')] + args, stdout=lf,
                                 stderr=subprocess.STDOUT, env=dict(os.environ, FNSTART=str(start), FNPROGRESS=prog))
        last, t, killed = None, time.time(), False
        while p.poll() is None:
            t1 = time.time(); time.sleep(0.5)
            if time.time() - t1 > 5: t = time.time()      # this process was paused (or the Mac slept): not a hang
            cur = open(prog).read() if os.path.exists(prog) else None
            if cur != last: last, t = cur, time.time()
            elif time.time() - t > (limit if cur else 120):
                p.kill(); p.wait(); killed = True; break
        text = open(log, errors='replace').read()
        for line in text.splitlines():
            if line.startswith('R ['): o.write(line[2:] + '\n')
        if '\nDONE' in text or text.startswith('DONE'): o.flush(); break
        cur = open(prog).read().split() if os.path.exists(prog) else []
        if len(cur) != 4:
            print('test process failed before any progress:\n' + text[-3000:], flush=True); sys.exit(1)
        idx, fn, phase, _ = cur
        o.write(json.dumps([int(idx), fn, [['', ('hang ' if killed else 'crash ') + phase, f'exit {p.returncode} ' + text[-120:]]]]) + '\n'); o.flush()
        start = int(idx) + 1
