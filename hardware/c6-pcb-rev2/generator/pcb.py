"""Build the PCB from design.py: place footprints, assign nets, outline, holes. Routing is done by Freerouting."""
import sys, json, os
sys.path.insert(0, '.')
import pcbnew
from design import PARTS, NETS, pin_net, PROJECT, POWER_NETS
from fpinfo import load

# Board fits the wall-base pocket of wall_base_print_ready_v2.scad with ~1 mm all round.
# Enclosure frame -> board frame: x_board = X_enc - 0.5, y_board = 64.5 - Y_enc (board y points down).
# Standoffs (enclosure) at X,Y = 4/62 -> holes at x = 3.5 / 61.5, y = 2.5 / 60.5 (58.0 mm square pitch).
W, H = 65.0, 64.2
ENC_DX, ENC_DY = 0.5, 64.5
OX, OY = 100.0, 50.0          # board origin on the KiCad sheet
def P(x, y): return pcbnew.VECTOR2I(pcbnew.FromMM(OX + x), pcbnew.FromMM(OY + y))
HOLES = {"H1": (3.5, 2.5), "H2": (61.5, 2.5), "H3": (3.5, 60.5), "H4": (61.5, 60.5)}
HOLE_KEEPOUT_R = 3.75        # standoff top is 5.8 mm across; keep copper off it and the screw head
# XIAO: antenna end at the top edge, USB pointing down into the board
XIAO_O = (40.12, 18.5)
ANT_KEEPOUT = (21.8, 0.0, 43.2, 5.0)        # no copper (tracks, vias, pour) on either layer under the antenna end
USB_CLEAR = (26.8, 23.3, 38.2, 42.8)
AC_ISLAND = (43.9, 41.8, 65.0, 64.2)      # 24 VAC only: no pour, no vias, no low-voltage tracks          # no parts in front of the USB-C socket (plug access)

# ref: (x, y, rotation) of the footprint origin (pad 1), mm from the board's top-left corner
PLACE = {   # started from the Rev 2.2 placement
    "R3": (40.2, 36.2, 90),
    "R17": (51.0, 13.2, 0),
    "D9": (39.6, 60.6, 0),
    "U4": (48.25, 26.4, 0),
    "R7": (2.5, 29.0, 90),
    "H3": (3.5, 60.5, 0),
    "R21": (44.95, 26.2, 90),
    "D8": (39.6, 56.4, 0),
    "U3": (15.12, 34.5, 180),
    "C7": (23.6, 31.4, 90),
    "R22": (44.95, 31.8, 90),
    "K1": (29.32, 45.2, -90),
    "H4": (61.5, 60.5, 0),
    "R5": (18.5, 29.8, 90),
    "D1": (20.5, 15.5, 90),
    "R10": (62.8, 27.6, 90),
    "R20": (44.2, 37.4, 90),
    "R1": (19.2, 35.4, 90),
    "J3": (51.0, 59.2, 0),
    "C2": (14.6, 15.2, 0),
    "D4": (45.6, 13.2, 0),
    "R2": (23.6, 37.0, 90),
    "D7": (6.4, 47.6, -90),
    "U1": (40.12, 18.5, 180),
    "R16": (51.0, 7.8, 0),
    "K3": (17.62, 45.2, -90),
    "D2": (20.0, 24.5, 90),
    "R15": (48.2, 37.3, 0),
    "C9": (23.0, 24.8, 0),
    "R18": (56.8, 12.6, 90),
    "C5": (56.5, 37.3, 0),
    "J2": (24.8, 59.2, 0),
    "U5": (53.8, 48.2, 90),
    "K2": (41.02, 45.2, -90),
    "D5": (19.5, 5.4, 90),
    "H2": (61.5, 2.5, 0),
    "Q3": (41.1, 30.5, 90),
    "D10": (62.8, 55.2, 90),
    "D3": (45.6, 7.8, 0),
    "JP2": (62.8, 31.3, 0),
    "R4": (40.2, 41.7, 90),
    "JP1": (5.8, 38.8, 0),
    "C1": (3.5, 9.6, 0),
    "D6": (2.1, 47.6, -90),
    "J4": (62.6, 8.8, 0),
    "H1": (3.5, 2.5, 0),
    "C6": (14.6, 21.8, 0),
    "Q1": (19.2, 41.6, 0),
    "R14": (54.0, 51.8, 0),
    "C3": (9.5, 38.8, 0),
    "R11": (2.5, 41.4, 90),
    "C8": (9.2, 11.8, 0),
    "R12": (59.4, 33.8, 90),
    "R19": (56.8, 18.6, 90),
    "C4": (50.5, 22.8, 0),
    "R8": (2.5, 35.2, 90),
    "R13": (50.1, 53.6, 90),
    "F1": (9.6, 5.0, 0),
    "R6": (62.8, 39.4, 90),
    "R9": (59.4, 27.6, 90),
    "J1": (9.5, 59.2, 0),
    "Q2": (47.8, 18.6, 0),
    "U2": (4.0, 21.2, 0),
}

NETCLASS_POWER = 0.5
def build(path):
    board = pcbnew.BOARD()
    ds = board.GetDesignSettings()
    ds.SetBoardThickness(pcbnew.FromMM(1.6))
    nets = {}
    for n in NETS:
        ni = pcbnew.NETINFO_ITEM(board, n)
        board.Add(ni)
        nets[n] = ni
    pn = pin_net()
    for ref, (lib_id, value, fpid, *_) in PARTS.items():
        fp = load(fpid)
        fp.SetReference(ref)
        fp.SetValue(value)
        fp.SetFPIDAsString(fpid)
        x, y, rot = PLACE[ref]
        board.Add(fp)
        fp.SetOrientationDegrees(rot)
        fp.SetPosition(P(x, y))
        for pad in fp.Pads():
            key = f'{ref}.{pad.GetNumber()}'
            if key in pn:
                pad.SetNet(nets[pn[key]])
        # keep reference text small and on silk
        fp.Reference().SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(0.8), pcbnew.FromMM(0.8)))
        fp.Reference().SetTextThickness(pcbnew.FromMM(0.12))
        fp.Value().SetVisible(False)
    add_rule_areas(board)
    # outline with 2.5 mm corner radius (the pocket corners are ~3 mm)
    r = 2.5
    def seg(x1, y1, x2, y2):
        s = pcbnew.PCB_SHAPE(board); s.SetShape(pcbnew.SHAPE_T_SEGMENT)
        s.SetStart(P(x1, y1)); s.SetEnd(P(x2, y2)); s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(pcbnew.FromMM(0.1)); board.Add(s)
    def arc(cx, cy, sx, sy, ex, ey):
        s = pcbnew.PCB_SHAPE(board); s.SetShape(pcbnew.SHAPE_T_ARC)
        mx = cx + (((sx + ex) / 2) - cx) * (r / max(1e-9, ((((sx + ex) / 2) - cx) ** 2 + (((sy + ey) / 2) - cy) ** 2) ** 0.5))
        my = cy + (((sy + ey) / 2) - cy) * (r / max(1e-9, ((((sx + ex) / 2) - cx) ** 2 + (((sy + ey) / 2) - cy) ** 2) ** 0.5))
        s.SetArcGeometry(P(sx, sy), P(mx, my), P(ex, ey)); s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(pcbnew.FromMM(0.1)); board.Add(s)
    seg(r, 0, W - r, 0); seg(W, r, W, H - r); seg(W - r, H, r, H); seg(0, H - r, 0, r)
    arc(W - r, r, W - r, 0, W, r); arc(W - r, H - r, W, H - r, W - r, H); arc(r, H - r, r, H, 0, H - r); arc(r, r, 0, r, r, 0)
    pcbnew.SaveBoard(path, board)
    return board

def rule_area(board, pts, tracks=True, vias=True, pour=True, footprints=False, name=""):
    z = pcbnew.ZONE(board)
    z.SetIsRuleArea(True)
    ls = pcbnew.LSET(); ls.AddLayer(pcbnew.F_Cu); ls.AddLayer(pcbnew.B_Cu)
    z.SetLayerSet(ls)
    z.SetDoNotAllowTracks(tracks); z.SetDoNotAllowVias(vias); z.SetDoNotAllowCopperPour(pour)
    z.SetDoNotAllowPads(False); z.SetDoNotAllowFootprints(footprints)
    if name: z.SetZoneName(name)
    o = z.Outline(); o.NewOutline()
    for x, y in pts: o.Append(pcbnew.FromMM(OX + x), pcbnew.FromMM(OY + y))
    board.Add(z)
    return z

def add_rule_areas(board):
    import math
    x0, y0, x1, y1 = ANT_KEEPOUT
    rule_area(board, [(x0, y0), (x1, y0), (x1, y1), (x0, y1)], name="ANTENNA_KEEPOUT")
    x0, y0, x1, y1 = USB_CLEAR
    rule_area(board, [(x0, y0), (x1, y0), (x1, y1), (x0, y1)], tracks=False, vias=False, pour=False, footprints=True, name="USB_PLUG_CLEARANCE")
    x0, y0, x1, y1 = AC_ISLAND
    rule_area(board, [(x0, y0), (x1, y0), (x1, y1), (x0, y1)], tracks=False, name="AC24_ISLAND")
    e = 0.9   # edge strip: Freerouting ignores the board-edge clearance, so fence it off
    for pts in ([(0, 0), (W, 0), (W, e), (0, e)], [(0, H - e), (W, H - e), (W, H), (0, H)],
                [(0, 0), (e, 0), (e, H), (0, H)], [(W - e, 0), (W, 0), (W, H), (W - e, H)]):
        rule_area(board, pts, pour=False, name="EDGE_STRIP")
    for h, (cx, cy) in HOLES.items():
        pts = [(cx + HOLE_KEEPOUT_R * math.cos(a * math.pi / 12), cy + HOLE_KEEPOUT_R * math.sin(a * math.pi / 12)) for a in range(24)]
        rule_area(board, pts, name=f"STANDOFF_{h}")

def write_project(pro_path):
    """Net classes and rules live in the .kicad_pro in KiCad 7."""
    pro = {
        "board": {"design_settings": {
            "defaults": {"board_outline_line_width": 0.1, "copper_line_width": 0.2, "copper_text_size_h": 1.5,
                         "copper_text_size_v": 1.5, "copper_text_thickness": 0.3, "silk_line_width": 0.12,
                         "silk_text_size_h": 1.0, "silk_text_size_v": 1.0, "silk_text_thickness": 0.15},
            "rules": {"min_clearance": 0.2, "min_track_width": 0.25, "min_via_diameter": 0.6, "min_through_hole_diameter": 0.3,
                      "min_via_annular_width": 0.13, "min_hole_to_hole": 0.25, "min_copper_edge_clearance": 0.4,
                      "min_silk_clearance": 0.0, "min_text_height": 0.7, "min_text_thickness": 0.12, "min_hole_clearance": 0.25, "min_resolved_spokes": 1},
            "rule_severities": {"silk_overlap": "ignore", "silk_over_copper": "warning", "silk_edge_clearance": "ignore",
                                "courtyards_overlap": "warning", "lib_footprint_issues": "ignore", "lib_footprint_mismatch": "ignore"},
            "track_widths": [0.0, 0.3, 0.6, 1.0], "via_dimensions": [{"diameter": 0.0, "drill": 0.0}, {"diameter": 0.8, "drill": 0.4}],
        }},
        "meta": {"filename": f"{PROJECT}.kicad_pro", "version": 1},
        "net_settings": {
            "classes": [
                {"name": "Default", "clearance": 0.25, "track_width": 0.3, "via_diameter": 0.8, "via_drill": 0.4,
                 "diff_pair_gap": 0.25, "diff_pair_width": 0.2, "diff_pair_via_gap": 0.25, "microvia_diameter": 0.3,
                 "microvia_drill": 0.1, "wire_width": 6, "bus_width": 12, "line_style": 0, "pcb_color": "rgba(0, 0, 0, 0.000)",
                 "schematic_color": "rgba(0, 0, 0, 0.000)"},
                {"name": "Power", "clearance": 0.25, "track_width": NETCLASS_POWER, "via_diameter": 1.0, "via_drill": 0.5,
                 "diff_pair_gap": 0.25, "diff_pair_width": 0.2, "diff_pair_via_gap": 0.25, "microvia_diameter": 0.3,
                 "microvia_drill": 0.1, "wire_width": 6, "bus_width": 12, "line_style": 0, "pcb_color": "rgba(0, 0, 0, 0.000)",
                 "schematic_color": "rgba(0, 0, 0, 0.000)"},
                {"name": "Supply", "clearance": 0.25, "track_width": 0.9, "via_diameter": 1.0, "via_drill": 0.5,
                 "diff_pair_gap": 0.25, "diff_pair_width": 0.2, "diff_pair_via_gap": 0.25, "microvia_diameter": 0.3,
                 "microvia_drill": 0.1, "wire_width": 6, "bus_width": 12, "line_style": 0, "pcb_color": "rgba(0, 0, 0, 0.000)",
                 "schematic_color": "rgba(0, 0, 0, 0.000)"},
                {"name": "AC24", "clearance": 0.3, "track_width": 0.6, "via_diameter": 0.8, "via_drill": 0.4,
                 "diff_pair_gap": 0.25, "diff_pair_width": 0.2, "diff_pair_via_gap": 0.25, "microvia_diameter": 0.3,
                 "microvia_drill": 0.1, "wire_width": 6, "bus_width": 12, "line_style": 0, "pcb_color": "rgba(0, 0, 0, 0.000)",
                 "schematic_color": "rgba(0, 0, 0, 0.000)"},
            ],
            "meta": {"version": 3},
            "netclass_assignments": None,
            "netclass_patterns": [{"netclass": "Power", "pattern": n} for n in POWER_NETS + ["+3V3"] if n != "+12V_IN"]
                                 + [{"netclass": "Supply", "pattern": "+12V_IN"}]
                                 + [{"netclass": "AC24", "pattern": n} for n in ("NEST_1", "NEST_2", "NEST_LED")],
        },
        "pcbnew": {"page_layout_descr_file": ""},
        "schematic": {"legacy_lib_dir": "", "legacy_lib_list": []},
        "sheets": [], "text_variables": {},
    }
    json.dump(pro, open(pro_path, "w"), indent=2)

if __name__ == '__main__':
    os.makedirs('out', exist_ok=True)
    pcb = f'out/{PROJECT}.kicad_pcb'
    build(pcb)
    write_project(f'out/{PROJECT}.kicad_pro')
    open('out/fp-lib-table','w').write('(fp_lib_table\n  (version 7)\n  (lib (name "erv_proxy")(type "KiCad")(uri "${KIPRJMOD}/erv_proxy.pretty")(options "")(descr "ERV proxy project footprints"))\n)\n')
    open('out/sym-lib-table','w').write('(sym_lib_table\n  (version 7)\n  (lib (name "erv_proxy")(type "KiCad")(uri "${KIPRJMOD}/erv_proxy.kicad_sym")(options "")(descr "ERV proxy project symbols"))\n)\n')
    print('placed', len(PARTS))
