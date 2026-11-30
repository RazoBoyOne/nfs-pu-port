"""Summary of run_fn.py results: every function in exactly one class.  usage: fn_report.py *.jsonl"""
import sys, json, collections
cls, det = collections.Counter(), {}
for f in sys.argv[1:]:
    for line in open(f):
        _, fn, res = json.loads(line)
        v = {r[1] for r in res}
        if any(x.startswith(('crash', 'hang')) for x in v): k = next(x for x in v if x.startswith(('crash', 'hang')))
        elif 'FAIL' in v:
            bad = {r[0] for r in res if r[1] == 'FAIL'}
            ok = {r[0] for r in res if r[1] == 'match'}
            k = 'FAIL only with an empty FPU stack' if bad == {'fpu0'} and 'fpu4' in ok else 'FAIL'
        elif 'match' in v: k = 'match'
        else: k = 'not compared: ' + '/'.join(sorted(v))
        cls[k] += 1
        if k != 'match': det.setdefault(k, []).append((fn, next((r for r in res if r[1] == 'FAIL'), res[0])))
print('functions:', sum(cls.values()))
for k, n in cls.most_common(): print(f'{n:6} {k}')
for k in sorted(det):
    if k.startswith(('FAIL', 'crash', 'hang')):
        print('==', k)
        for fn, r in sorted(det[k]): print(fn, ' '.join(r)[:170])
