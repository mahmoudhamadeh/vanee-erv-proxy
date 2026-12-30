"""Check the relay logic from the PCB's own pad nets, using the datasheet contact types.
Usage: failsafe_check.py board.kicad_pcb   (run with KiCad's python)"""
import sys, pcbnew
b=pcbnew.LoadBoard(sys.argv[1]); P={}
for f in b.GetFootprints():
    for p in f.Pads(): P[f"{f.GetReference()}.{p.GetNumber()}"]=p.GetNetname().lstrip('/')
val={f.GetReference():f.GetValue() for f in b.GetFootprints()}
# contact: (pin, pin, LED anode, LED cathode, closed when LED is off)
def contacts(v):
    if 'AQW612' in v: return [(8,7,1,2,True),(6,5,3,4,False)]      # datasheet: 7-8 NC, 5-6 NO
    nc='AQW414' in v or 'AQY412' in v
    return [(8,7,1,2,nc),(6,5,3,4,nc)]
def lit(a,k,q1,q3):
    """LED lit if its string reaches +12V on one side (via resistors/LEDs) and a conducting transistor on the other."""
    leds=[(P[f'{r}.{x}'],P[f'{r}.{y}']) for r in('K1','K2','K3') for x,y in((1,2),(3,4))]
    res=[(P[f'{r}.1'],P[f'{r}.2']) for r in('R3','R4','R20')]
    up={'+12V'}; dn=set()
    if q1: dn.add(P['Q1.3'])
    if q3: dn.add(P['Q3.3'])
    for _ in range(9):
        for x,y in res:
            if x in up: up.add(y)
        for x,y in leds:
            if x in up: up.add(y)
            if y in dn: dn.add(x)
    return a in up and k in dn
def groups(q1,q3):
    par={}
    def f(x):
        while par.setdefault(x,x)!=x: x=par[x]
        return x
    for r in('K1','K2','K3'):
        for a,c,x,y,nc in contacts(val[r]):
            if lit(P[f'{r}.{x}'],P[f'{r}.{y}'],q1,q3)!=nc: par[f(P[f'{r}.{a}'])]=f(P[f'{r}.{c}'])
    return f
bad=0
for name,q1,q3,want in (('power off / no firmware / bypass',0,0,'direct'),('changeover (15 ms)',1,0,'open'),('proxy active',1,1,'proxy'),
                        ('fault: BUS_EN only',0,1,None)):
    f=groups(q1,q3); j=lambda a,c:f(a)==f(c)
    direct=[j('ERV_A','SCR_A'),j('ERV_B','SCR_B')]; pa=[j('ERV_A','BUSA_A'),j('ERV_B','BUSA_B')]; pb=[j('SCR_A','BUSB_A'),j('SCR_B','BUSB_B')]
    short=j('ERV_A','ERV_B') or j('SCR_A','SCR_B')
    ok={'direct':all(direct) and not any(pa+pb),'open':not any(direct+pa+pb),'proxy':all(pa+pb) and not any(direct),None:True}[want] and not short
    bad+=not ok
    print(f"{'OK  ' if ok else 'BAD '} {name:34s} ERV-screen direct={direct}  ERV-U3={pa}  screen-U4={pb}  A/B short={short}")
sys.exit(bad>0)
