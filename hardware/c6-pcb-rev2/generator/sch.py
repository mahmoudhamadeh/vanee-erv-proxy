"""Write the KiCad 7 schematic from design.py (symbols placed in blocks, pins tied with net labels)."""
import sys, uuid, datetime
sys.path.insert(0, '.')
from sexp import parse, dump, find, Sym
from libinfo import resolve, pins
from design import PARTS, NETS, NO_CONNECT, pin_net, PROJECT

def U(): return str(uuid.uuid4())
ROOT = U()
PN = pin_net()

# (x, y) on A3, mm; everything on the 2.54 grid
G = 2.54
def g(v): return round(v / G) * G
PLACE = {
    # power path
    "J1": (40, 50), "F1": (85, 48), "D1": (115, 48), "C1": (145, 53), "U2": (180, 48), "C2": (215, 53), "D2": (245, 48),
    "U1": (330, 60),
    # switching
    "J2": (40, 105), "K1": (95, 110), "K2": (160, 110), "K3": (225, 110),
    "R3": (275, 105), "R4": (295, 105), "Q1": (335, 115), "R1": (365, 110), "R2": (385, 115),
    # transceivers
    "U3": (75, 170), "R7": (115, 165), "R8": (130, 165), "R11": (145, 165), "JP1": (170, 165), "C3": (190, 165), "R5": (205, 165),
    "U4": (255, 170), "R9": (295, 165), "R10": (310, 165), "R12": (325, 165), "JP2": (350, 165), "C4": (370, 165), "R6": (385, 165),
    # nest
    "J3": (40, 235), "R13": (85, 233), "R14": (105, 238), "U5": (145, 238), "R15": (185, 233), "C5": (205, 238),
    # indicators
    "R16": (60, 268), "D3": (80, 272), "R17": (115, 268), "D4": (135, 272), "Q2": (170, 275), "R18": (200, 268), "R19": (220, 275),
    # mounting holes
    "H1": (300, 230), "H2": (315, 230), "H3": (330, 230), "H4": (345, 230),
}
FLAGS = [("+12V_IN", (240, 225)), ("GND", (255, 225)), ("+12V", (270, 225)), ("5V_XIAO", (285, 225))]
TEXTS = [
    ("Power: 12 V tapped from the ERV line (fused, reverse-protected) -> 5 V switcher -> XIAO (3V3 from its regulator)", 25, 25),
    ("Fail-safe link: K1 Form B joins screen and ERV when unpowered; K2/K3 Form A connect the transceivers only while LINK is high", 25, 87),
    ("RS-485 transceivers: DE driven by the UART RTS (ESP-IDF RS485 half-duplex). 680R bias, 120R termination by jumper (fit only if needed)", 25, 140),
    ("Nest ventilation call: 24 VAC from the Nest/furnace -> AC opto. NEST_IN low = call", 25, 215),
    ("Indicators: PWR = XIAO 3V3 present. BYPASS lit while LINK is low (Q2 shorts it out when the proxy is active)", 25, 255),
]

symdefs = {}
def libsym(lib_id):
    if lib_id in symdefs: return symdefs[lib_id]
    lib, name = lib_id.split(':')
    if lib == 'erv_proxy':
        L = parse(open('out/erv_proxy.kicad_sym').read())[0]
        s = [x for x in find(L, 'symbol') if x[1] == name][0]
    else:
        s = resolve(lib, name)
    s = list(s)
    s[1] = lib_id
    symdefs[lib_id] = s
    return s

def fmt(v): return ('%.3f' % v).rstrip('0').rstrip('.')

out_items = []
def wire(x1, y1, x2, y2):
    out_items.append(f'  (wire (pts (xy {fmt(x1)} {fmt(y1)}) (xy {fmt(x2)} {fmt(y2)})) (stroke (width 0) (type default)) (uuid {U()}))')
def label(name, x, y, ang):
    just = {0: 'left bottom', 90: 'left bottom', 180: 'right bottom', 270: 'right bottom'}[ang]
    out_items.append(f'  (label "{name}" (at {fmt(x)} {fmt(y)} {ang}) (fields_autoplaced) (effects (font (size 1.27 1.27)) (justify {just})) (uuid {U()}))')
def noconn(x, y):
    out_items.append(f'  (no_connect (at {fmt(x)} {fmt(y)}) (uuid {U()}))')
DIRV = {0: (1, 0), 90: (0, -1), 180: (-1, 0), 270: (0, 1)}

def place_symbol(ref, lib_id, value, fp, x, y):
    s = libsym(lib_id)
    ps = pins(s)
    pin_lines = ''.join(f'    (pin "{p[0]}" (uuid {U()}))\n' for p in ps)
    ys = [p[4] for p in ps] or [0]
    top = max(ys)
    xs = [p[3] for p in ps] or [0]
    if len(ps) <= 3 and max(abs(v) for v in xs) < 6:
        rx, ry, vx, vy, j = x + 2.54, y - 0.635, x + 2.54, y + 1.905, 'left'
    else:
        rx, ry, vx, vy, j = x + min(xs) + 2.54, y - top - 3.81, x + min(xs) + 2.54, y - top - 1.905, 'left'
        if lib_id.startswith('Connector'):
            rx, ry, vx, vy = x - 2.54, y - top - 3.81, x - 2.54, y - top - 1.905
    hide_ref = ' hide' if lib_id.startswith('Mechanical') else ''
    out_items.append(
        f'  (symbol (lib_id "{lib_id}") (at {fmt(x)} {fmt(y)} 0) (unit 1) (in_bom yes) (on_board yes) (dnp no) (uuid {U()})\n'
        f'    (property "Reference" "{ref}" (at {fmt(rx)} {fmt(ry)} 0) (effects (font (size 1.27 1.27)) (justify {j})))\n'
        f'    (property "Value" "{value}" (at {fmt(vx)} {fmt(vy)} 0) (effects (font (size 1.27 1.27)) (justify {j})))\n'
        f'    (property "Footprint" "{fp}" (at {fmt(x)} {fmt(y)} 0) (effects (font (size 1.27 1.27)) hide))\n'
        f'    (property "Datasheet" "~" (at {fmt(x)} {fmt(y)} 0) (effects (font (size 1.27 1.27)) hide))\n'
        + pin_lines +
        f'    (instances (project "{PROJECT}" (path "/{ROOT}" (reference "{ref}") (unit 1))))\n  )')
    for num, name, typ, px, py, ang, ln in ps:
        ex, ey = x + px, y - py
        key = f'{ref}.{num}'
        if key in NO_CONNECT or typ == 'no_connect':
            if typ != 'no_connect': noconn(ex, ey)
            continue
        net = PN.get(key)
        if net is None:
            raise SystemExit(f'unassigned pin {key} ({name})')
        out_ang = int((ang + 180) % 360)
        dx, dy = DIRV[out_ang]
        wx, wy = ex + dx * 2.54, ey + dy * 2.54
        wire(ex, ey, wx, wy)
        label(net, wx, wy, out_ang)

pwr_n = 0
def place_flag(net, x, y):
    global pwr_n
    pwr_n += 1
    lib_id = 'power:PWR_FLAG'
    libsym(lib_id)
    out_items.append(
        f'  (symbol (lib_id "{lib_id}") (at {fmt(x)} {fmt(y)} 0) (unit 1) (in_bom yes) (on_board yes) (dnp no) (uuid {U()})\n'
        f'    (property "Reference" "#FLG0{pwr_n}" (at {fmt(x)} {fmt(y-1.9)} 0) (effects (font (size 1.27 1.27)) hide))\n'
        f'    (property "Value" "PWR_FLAG" (at {fmt(x)} {fmt(y-3.81)} 0) (effects (font (size 1.27 1.27))))\n'
        f'    (property "Footprint" "" (at {fmt(x)} {fmt(y)} 0) (effects (font (size 1.27 1.27)) hide))\n'
        f'    (property "Datasheet" "~" (at {fmt(x)} {fmt(y)} 0) (effects (font (size 1.27 1.27)) hide))\n'
        f'    (pin "1" (uuid {U()}))\n'
        f'    (instances (project "{PROJECT}" (path "/{ROOT}" (reference "#FLG0{pwr_n}") (unit 1))))\n  )')
    wire(x, y, x, y + 2.54)
    label(net, x, y + 2.54, 270)

def build():
    for ref, (lib_id, value, fp, *_) in PARTS.items():
        x, y = PLACE[ref]
        place_symbol(ref, lib_id, value, fp, g(x), g(y))
    for net, (x, y) in FLAGS:
        place_flag(net, g(x), g(y))
    for t, x, y in TEXTS:
        out_items.append(f'  (text "{t}" (at {fmt(g(x))} {fmt(g(y))} 0) (effects (font (size 2 2) (thickness 0.3) bold) (justify left bottom)) (uuid {U()}))')
    libs = '\n'.join('    ' + dump(s, 2) for s in symdefs.values())
    today = datetime.date.today().isoformat()
    doc = (f'(kicad_sch (version 20230121) (generator eeschema)\n  (uuid {ROOT})\n  (paper "A3")\n'
           f'  (title_block (title "VanEE ERV dual-bus proxy - XIAO ESP32-C6") (date "{today}") (rev "2.0")\n'
           f'    (comment 1 "All through-hole. Screen (Bus B) <-> ESP <-> ERV (Bus A); PhotoMOS fail-safe bypass")\n'
           f'    (comment 2 "Generated from design.py - schematic and PCB share one netlist"))\n'
           f'  (lib_symbols\n{libs}\n  )\n' + '\n'.join(out_items) +
           f'\n  (sheet_instances (path "/" (page "1")))\n)\n')
    open(f'out/{PROJECT}.kicad_sch', 'w').write(doc)
    print('schematic written,', len(PARTS), 'parts')

if __name__ == '__main__':
    build()
