import sys; sys.path.insert(0,'.')
from sexp import parse, find
from design import NETS, PARTS
N = parse(open(sys.argv[1]).read())[0]
nets = find(N, 'nets')[0]
got = {}
for n in find(nets, 'net'):
    name = find(n, 'name')[0][1].lstrip('/')
    nodes = sorted(f"{find(x,'ref')[0][1]}.{find(x,'pin')[0][1]}" for x in find(n, 'node') if not find(x,'ref')[0][1].startswith('#'))
    if nodes: got[name] = nodes
want = {k: sorted(v) for k, v in NETS.items()}
bad = 0
for k in want:
    if k not in got: print('MISSING net', k); bad += 1
    elif got[k] != want[k]: print('DIFF', k, got[k], want[k]); bad += 1
for k in got:
    if k not in want and not k.startswith('unconnected'): print('EXTRA net', k, got[k]); bad += 1
comps = find(N, 'components')[0]
refs = {find(c,'ref')[0][1] for c in find(comps,'comp')}
print('components', len(refs), 'missing', set(PARTS)-refs)
print('netlist check:', 'OK' if bad == 0 else f'{bad} problems', len(got), 'nets')
