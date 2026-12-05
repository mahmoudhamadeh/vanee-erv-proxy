import sys; sys.path.insert(0,'.')
import pcbnew, re, collections
b = pcbnew.LoadBoard(sys.argv[1])
rep = sys.argv[1].replace('.kicad_pcb', '_drc.rpt')
pcbnew.WriteDRCReport(b, rep, pcbnew.EDA_UNITS_MILLIMETRES, True)
txt = open(rep).read()
print('\n'.join(l for l in txt.splitlines() if l.startswith('**')))
kinds = collections.Counter(re.findall(r'^\[(\w+)\]', txt, re.M))
print(kinds)
if len(sys.argv) > 2:
    for blk in txt.split('\n['):
        if any(k in blk.split(']')[0] for k in sys.argv[2].split(',')): print('[' + blk.strip()[:400]); print('---')
