"""place -> route low-voltage nets with Freerouting (24 VAC island fenced off) -> add fixed 24 VAC tracks."""
import sys, subprocess, os, shutil
sys.path.insert(0,'.')
import pcbnew, pcb
from sesimport import import_ses
AC=("NEST_1","NEST_2","NEST_LED")
AC_TRACKS=__import__('json').load(open('ac_tracks.json'))   # hand-checked 24 VAC routing, mm on the sheet
STEP=sys.argv[2] if len(sys.argv)>2 else ''
OUT,R='out/erv_proxy.kicad_pcb','out/route.kicad_pcb'
def prep():
    b=pcbnew.LoadBoard(OUT)
    for f in b.GetFootprints():
        for p in f.Pads():
            if p.GetNetname() in AC: p.SetNetCode(0)
    for z in b.Zones():
        if z.GetZoneName()=="AC24_ISLAND": z.SetDoNotAllowTracks(True)
    pcbnew.ExportSpecctraDSN(b,'out/route.dsn')
def imp():
    b=pcbnew.LoadBoard(OUT); print('seg/via',import_ses(b,'out/route.ses'))
    nets=b.GetNetsByName()
    for n,l,w,x1,y1,x2,y2 in AC_TRACKS:
        t=pcbnew.PCB_TRACK(b); t.SetStart(pcbnew.VECTOR2I(pcbnew.FromMM(x1),pcbnew.FromMM(y1))); t.SetEnd(pcbnew.VECTOR2I(pcbnew.FromMM(x2),pcbnew.FromMM(y2)))
        t.SetWidth(pcbnew.FromMM(w)); t.SetLayer(b.GetLayerID(l)); t.SetNet(nets[n]); b.Add(t)
    b.BuildConnectivity(); print('UNROUTED',b.GetConnectivity().GetUnconnectedCount(False)); pcbnew.SaveBoard(OUT,b)
if STEP: globals()[STEP](); sys.exit()
def run(*a): return subprocess.run(['/usr/bin/python3',*a],capture_output=True,text=True).stdout   # fresh process = net classes reloaded
def attempt(i, passes):
    run('pcb.py'); run('routeall.py','0','prep')
    subprocess.run(['xvfb-run','-a','java','-jar',os.path.expanduser('~/tools/fr.jar'),'-de','out/route.dsn','-do','out/route.ses','-mp',str(passes),'-mt','1'],capture_output=True,timeout=280)
    o=run('routeall.py','0','imp'); print(o.strip().splitlines()[-1]); return int(o.split('UNROUTED')[1].split()[0])
best=99
for i in range(int(sys.argv[1])):
    try: u=attempt(i,120)
    except Exception as e: print('fail',e); continue
    print('attempt',i,'unrouted',u,flush=True)
    if u<best: best=u; shutil.copy('out/erv_proxy.kicad_pcb','out/routed.kicad_pcb')
    if u==0: break
