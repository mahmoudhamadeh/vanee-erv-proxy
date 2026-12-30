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
    "J1": (35, 50), "F1": (70, 48), "D5": (90, 53), "D1": (112, 48), "C1": (135, 53), "C8": (150, 53), "U2": (180, 48), "C2": (210, 53),
    "C6": (225, 53), "D2": (245, 48), "C7": (265, 53), "C9": (280, 53), "U1": (335, 60), "J4": (395, 58),
    "J2": (35, 105), "K1": (85, 110), "K2": (145, 110), "K3": (205, 110),
    "R3": (245, 105), "R4": (260, 105), "R20": (275, 105), "R1": (300, 105), "R2": (315, 115), "Q1": (335, 115),
    "R21": (355, 105), "R22": (370, 115), "Q3": (390, 115),
    "U3": (65, 172), "R7": (105, 167), "R8": (120, 167), "R11": (135, 167), "JP1": (160, 167), "C3": (180, 167), "R5": (195, 167),
    "U4": (240, 172), "R9": (280, 167), "R10": (295, 167), "R12": (310, 167), "JP2": (335, 167), "C4": (355, 167), "R6": (370, 167),
    "J3": (35, 235), "D10": (65, 238), "R13": (90, 233), "R14": (110, 238), "U5": (145, 238), "R15": (185, 233), "C5": (205, 238),
    "D6": (240, 225), "D7": (240, 240), "D8": (270, 225), "D9": (270, 240),
    "R16": (45, 264), "D3": (70, 266), "R17": (100, 264), "D4": (125, 266), "Q2": (160, 268), "R18": (190, 264), "R19": (210, 268),
    "H1": (345, 205), "H2": (360, 205), "H3": (375, 205), "H4": (390, 205),
}
FLAGS = [("+12V_IN", (300, 225)), ("GND", (315, 225)), ("+12V", (330, 225)), ("5V_XIAO", (300, 240))]
TEXTS = [
    ("Power: 12 V tapped from the ERV line (fuse, surge clamp, reverse protection) -> 5 V switcher -> XIAO", 25, 25),
    ("Fail-safe link: K1 (normally closed) joins screen and ERV when unpowered. BYP_OFF opens K1 first, then BUS_EN closes K2/K3 15 ms later", 25, 87),
    ("RS-485 transceivers: DE driven by the UART RTS. 470R bias, 120R termination by jumper (fit only if needed)", 25, 143),
    ("Nest call: 24 VAC -> AC opto. NEST_IN low = call", 25, 215),
    ("RS-485 surge clamps", 230, 215),
    ("Indicators: PWR = 3V3 present. BYPASS lit while BUS_EN is low", 25, 254),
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
           f'  (title_block (title "VanEE ERV dual-bus proxy - XIAO ESP32-C6") (date "{today}") (rev "2.3")\n'
           f'    (comment 1 "All through-hole. Screen (Bus B) <-> ESP <-> ERV (Bus A); PhotoMOS fail-safe bypass")\n'
           f'    (comment 2 "Generated from design.py - schematic and PCB share one netlist"))\n'
           f'  (lib_symbols\n{libs}\n  )\n' + '\n'.join(out_items) +
           f'\n  (sheet_instances (path "/" (page "1")))\n)\n')
    open(f'out/{PROJECT}.kicad_sch', 'w').write(doc)
    print('schematic written,', len(PARTS), 'parts')

if __name__ == '__main__':
    build()
