import sys; sys.path.insert(0,'.')
from sexp import *
def load(lib):
    return parse(open(f'/usr/share/kicad/symbols/{lib}.kicad_sym').read())[0]
def get(lib, name):
    L = load(lib)
    for s in find(L, 'symbol'):
        if s[1] == name: return s, L
    raise KeyError(name)
def pins(sym):
    out=[]
    def walk(x):
        for e in x:
            if isinstance(e, list):
                if e and e[0]=='pin':
                    at=find(e,'at')[0]; nm=find(e,'name')[0][1]; num=find(e,'number')[0][1]; ln=find(e,'length')[0][1]
                    out.append((num,nm,str(e[1]),float(at[1]),float(at[2]),float(at[3]) if len(at)>3 else 0,float(ln)))
                else: walk(e)
    walk(sym); return out
if __name__=='__main__':
    for lib,name in [('Interface_UART','MAX3485'),('Isolator','H11AA1'),('Regulator_Switching','R-78E5.0-1.0'),('Transistor_BJT','2N3904'),('Device','R'),('Device','C'),('Device','C_Polarized'),('Device','D_Schottky'),('Device','Polyfuse'),('Connector','Screw_Terminal_01x04'),('Connector','Screw_Terminal_01x02'),('Connector_Generic','Conn_01x02'),('Mechanical','MountingHole'),('power','PWR_FLAG')]:
        s,L=get(lib,name); ext=find(s,'extends')
        print(lib,name,'extends',ext[0][1] if ext else '-', pins(s))

import copy
def resolve(lib, name):
    """Return a standalone symbol definition (list) named name, with extends flattened."""
    s, L = get(lib, name)
    ext = find(s, 'extends')
    if not ext: return copy.deepcopy(s)
    parent = resolve(lib, ext[0][1])
    pname = parent[1]
    out = [Sym('symbol'), name]
    # header flags from parent (pin_names, pin_numbers, in_bom, on_board, exclude...)
    for e in parent[2:]:
        if isinstance(e, list) and e[0] in ('property', 'symbol', 'extends'): continue
        out.append(copy.deepcopy(e))
    for e in s[2:]:
        if isinstance(e, list) and e[0] == 'property': out.append(copy.deepcopy(e))
    for e in find(parent, 'symbol'):
        sub = copy.deepcopy(e); sub[1] = sub[1].replace(pname, name, 1); out.append(sub)
    return out
