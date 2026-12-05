import sys, subprocess, os, time
sys.path.insert(0,'.')
import pcbnew
pcb = sys.argv[1]; passes = sys.argv[2] if len(sys.argv)>2 else '40'
b = pcbnew.LoadBoard(pcb)
dsn = pcb.replace('.kicad_pcb', '.dsn'); ses = pcb.replace('.kicad_pcb', '.ses')
if False: os.remove(ses)
print('export dsn', pcbnew.ExportSpecctraDSN(b, dsn))
t=time.time()
r = subprocess.run(['xvfb-run','-a','java','-jar',os.path.expanduser('~/tools/fr.jar'),'-de',dsn,'-do',ses,'-mp',passes,'-mt','1'],
                   capture_output=True, text=True, timeout=1500)
print('freerouting rc', r.returncode, 'secs', int(time.time()-t))
print('\n'.join(l for l in (r.stdout+r.stderr).splitlines() if 'JAVA_TOOL' not in l)[-1500:])
if False:
    print('import ses', pcbnew.ImportSpecctraSES(b, ses))
    pcbnew.SaveBoard(pcb, b)
