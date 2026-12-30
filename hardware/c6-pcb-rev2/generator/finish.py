"""After routing: GND pours, silkscreen labels, tidy reference text, DRC."""
import sys; sys.path.insert(0,'.')
import pcbnew
from pcb import W, H, P, OX, OY
mm = pcbnew.FromMM

def add_zone(b, layer, net):
    z = pcbnew.ZONE(b)
    z.SetLayer(layer); z.SetNet(net)
    z.SetLocalClearance(mm(0.3)); z.SetMinThickness(mm(0.25))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
    z.SetThermalReliefGap(mm(0.4)); z.SetThermalReliefSpokeWidth(mm(0.5))
    z.SetIsFilled(False)
    o = z.Outline(); o.NewOutline()
    m = 0.5
    for x, y in ((m, m), (W - m, m), (W - m, H - m), (m, H - m)):
        o.Append(mm(OX + x), mm(OY + y))
    b.Add(z)
    return z

def text(b, s, x, y, size=1.0, layer=pcbnew.F_SilkS, rot=0, bold=False):
    t = pcbnew.PCB_TEXT(b); t.SetText(s); t.SetPosition(P(x, y)); t.SetLayer(layer)
    t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size))); t.SetTextThickness(mm(max(0.15, size * (0.2 if bold else 0.15))))
    t.SetTextAngleDegrees(rot)
    if layer == pcbnew.B_SilkS: t.SetMirrored(True)
    b.Add(t); return t

def line(b, x1, y1, x2, y2, layer=pcbnew.F_SilkS):
    s = pcbnew.PCB_SHAPE(b); s.SetShape(pcbnew.SHAPE_T_SEGMENT); s.SetStart(P(x1, y1)); s.SetEnd(P(x2, y2))
    s.SetLayer(layer); s.SetWidth(mm(0.15)); b.Add(s)
def dot(b, x, y):
    s = pcbnew.PCB_SHAPE(b); s.SetShape(pcbnew.SHAPE_T_CIRCLE); s.SetCenter(P(x, y)); s.SetEnd(P(x + 0.25, y))
    s.SetLayer(pcbnew.F_SilkS); s.SetWidth(mm(0.15)); s.SetFilled(True); b.Add(s)

def stitch(b, gnd, pitch=5.0):
    """GND vias wherever both pours are solid around the point (0.8/0.4 mm)."""
    import math
    zs = {l: [z for z in b.Zones() if not z.GetIsRuleArea() and z.GetLayer() == l][0] for l in (pcbnew.F_Cu, pcbnew.B_Cu)}
    crts = [f.GetCourtyard(pcbnew.F_CrtYd).BBox() for f in b.GetFootprints() if not f.GetReference().startswith('H')]
    pts = []
    for i in range(int(W * 2)):
        for j in range(int(H * 2)):
            x, y = 1.5 + i * 0.5, 1.5 + j * 0.5
            if any((x - a) ** 2 + (y - c) ** 2 < pitch ** 2 for a, c in pts): continue
            ring = [P(x + r * math.cos(t * math.pi / 8), y + r * math.sin(t * math.pi / 8)) for r in (0, 0.4, 0.75) for t in range(16)]
            if any(c.Contains(P(x, y)) for c in crts): continue
            if all(zs[l].HitTestFilledArea(l, q, 0) for l in zs for q in ring): pts.append((x, y))
    for x, y in pts:
        v = pcbnew.PCB_VIA(b); v.SetPosition(P(x, y)); v.SetWidth(mm(0.8)); v.SetDrill(mm(0.4)); v.SetNet(gnd); v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); b.Add(v)
    print('stitching vias', len(pts))

def bbox_mm(bb): return (pcbnew.ToMM(bb.GetLeft()), pcbnew.ToMM(bb.GetTop()), pcbnew.ToMM(bb.GetRight()), pcbnew.ToMM(bb.GetBottom()))
def overlap(a, c, m=0.15): return not (a[2] + m <= c[0] or c[2] + m <= a[0] or a[3] + m <= c[1] or c[3] + m <= a[1])

def place_refs(b, extra_blocks):
    pads = [bbox_mm(p.GetBoundingBox()) for fp in b.GetFootprints() for p in fp.Pads()]
    holes = [bbox_mm(fp.GetBoundingBox(False, False)) for fp in b.GetFootprints() if fp.GetReference().startswith('H')]
    taken = list(extra_blocks)
    edge = (OX + 0.3, OY + 0.3, OX + W - 0.3, OY + H - 0.3)
    for fp in sorted(b.GetFootprints(), key=lambda f: f.GetReference()):
        ref = fp.Reference()
        if fp.GetReference().startswith('H'):
            ref.SetVisible(False); continue
        sz = 0.8
        ref.SetTextSize(pcbnew.VECTOR2I(mm(sz), mm(sz))); ref.SetTextThickness(mm(0.15))
        cy = fp.GetCourtyard(pcbnew.F_CrtYd).BBox() if not fp.GetCourtyard(pcbnew.F_CrtYd).IsEmpty() else fp.GetBoundingBox(False, False)
        l, t, r, bt = bbox_mm(cy)
        cx, cyc = (l + r) / 2, (t + bt) / 2
        n = len(fp.GetReference()); tw, th = 0.75 * sz * n + 0.2, sz + 0.2
        cands = [(cx, t - th / 2 - 0.05, 0), (cx, bt + th / 2 + 0.05, 0), (l - th / 2 - 0.05, cyc, 90), (r + th / 2 + 0.05, cyc, 90),
                 (cx, t + th / 2 + 0.1, 0), (cx, bt - th / 2 - 0.1, 0), (cx, cyc, 0), (cx, cyc, 90)]
        ref.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_CENTER); ref.SetVertJustify(pcbnew.GR_TEXT_V_ALIGN_CENTER)
        ref.SetKeepUpright(True)
        best = None
        for (x, y, rot) in cands:
            for ang in (rot, rot - fp.GetOrientationDegrees()):
                ref.SetTextAngleDegrees(ang); ref.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
                box = bbox_mm(ref.GetBoundingBox())
                if (box[2] - box[0] > box[3] - box[1]) == (rot == 0): break
            if box[0] < edge[0] or box[1] < edge[1] or box[2] > edge[2] or box[3] > edge[3]: continue
            if any(overlap(box, p) for p in pads + holes + taken): continue
            best = (x, y, ang, box); break
        if best is None:
            pts = sorted(((dx * 0.5, dy * 0.5) for dx in range(-10, 11) for dy in range(-10, 11)), key=lambda d: d[0] ** 2 + d[1] ** 2)
            for dx, dy in pts:
                for ang in (0, 90, -fp.GetOrientationDegrees(), 90 - fp.GetOrientationDegrees()):
                    ref.SetTextAngleDegrees(ang); ref.SetPosition(pcbnew.VECTOR2I(mm(cx + dx), mm(cyc + dy)))
                    box = bbox_mm(ref.GetBoundingBox())
                    if box[0] < edge[0] or box[1] < edge[1] or box[2] > edge[2] or box[3] > edge[3]: continue
                    if any(overlap(box, p) for p in pads + holes + taken): continue
                    best = (cx + dx, cyc + dy, ang, box); break
                if best: break
        if best is None:
            print('ref under part:', fp.GetReference())
            x, y, ang = cx, cyc, 0
        else:
            x, y, ang, box = best
        ref.SetTextAngleDegrees(ang); ref.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
        box = bbox_mm(ref.GetBoundingBox())
        taken.append(box)

if __name__ == '__main__':
    path = sys.argv[1]
    b = pcbnew.LoadBoard(path)
    for z in list(b.Zones()):
        if not z.GetIsRuleArea(): b.Remove(z)
    for d in list(b.GetDrawings()):
        if isinstance(d, pcbnew.PCB_TEXT): b.Remove(d)
    gnd = b.FindNet('GND')
    add_zone(b, pcbnew.F_Cu, gnd); add_zone(b, pcbnew.B_Cu, gnd)
    blocks = []
    # terminal labels between the PhotoMOS row and the terminal bodies
    fps = {f.GetReference(): f for f in b.GetFootprints()}
    def pad_xy(ref, n):
        p = [q for q in fps[ref].Pads() if q.GetNumber() == str(n)][0].GetPosition()
        return pcbnew.ToMM(p.x) - OX, pcbnew.ToMM(p.y) - OY
    ylab = pad_xy('J1', 1)[1] - 4.35
    for ref, labels in (('J1', ['12V', 'GND', 'A', 'B']), ('J2', ['12V', 'GND', 'A', 'B']), ('J3', ['~', '~'])):
        for i, s in enumerate(labels, 1):
            x, _ = pad_xy(ref, i)
            t = text(b, s, x, ylab, 0.75, bold=True)
            blocks.append(bbox_mm(t.GetBoundingBox()))
    # titles on the bottom silk, under the terminals
    for ref, s in (('J1', 'ERV'), ('J2', 'SCREEN'), ('J3', 'NEST 24VAC')):
        x1, y1 = pad_xy(ref, 1); n = len(fps[ref].Pads())
        x2, _ = pad_xy(ref, n)
        text(b, s, (x1 + x2) / 2, y1 + 2.6, 1.0, layer=pcbnew.B_SilkS, bold=True)
    for k, s in enumerate(('ERV PROXY rev 2.3', 'XIAO ESP32-C6', 'holes 58 mm square')):
        text(b, s, 32.5, 27.0 + k * 1.5, 0.8, layer=pcbnew.B_SilkS)
    text(b, 'NO COPPER: ANTENNA', 32.5, 3.0, 0.8, layer=pcbnew.B_SilkS)
    text(b, '24VAC AREA', 54.0, 44.0, 0.9, layer=pcbnew.B_SilkS, bold=True)
    text(b, 'ERV', 5.6, 54.85, 0.8, bold=True); text(b, 'SCREEN', 22.4, 60.0, 0.8, rot=90)
    text(b, 'PWR', 43.0, 7.8, 0.8, rot=90, bold=True)
    text(b, 'BYPASS', 43.0, 13.2, 0.8, rot=90, bold=True)
    text(b, 'USB-C PLUG', 32.5, 29.0, 0.8); text(b, 'KEEP FREE', 32.5, 30.6, 0.8)
    text(b, '24VAC ONLY', 45.6, 58.0, 0.9, rot=90, bold=True)
    # K1 takes one DIP-8 or two DIP-4: mark the split and the second chip's pin 1 (hidden under the chips later)
    text(b, 'AQW414', 25.5, 47.9, 0.7); text(b, 'or 2x AQY412EH', 25.5, 49.6, 0.7)
    line(b, 25.51, 46.6, 25.51, 47.2); line(b, 25.51, 50.6, 25.51, 51.4)
    dot(b, 24.24, 47.0); dot(b, 29.32, 47.0)
    for n, s in enumerate(('GND', '5V', '3V3', 'BYP', 'BUS', 'NST'), 1):
        x, y = pad_xy('J4', n); text(b, s, x - 2.3, y, 0.7)
    # 24 VAC boundary on both sides
    for l in (pcbnew.F_SilkS, pcbnew.B_SilkS):
        for a in range(0, 21, 3):
            if l == pcbnew.B_SilkS or a not in (6, 9, 12): line(b, 44.1 + a, 42.1, min(44.1 + a + 2, 64.6), 42.1, l)
            line(b, 44.1, 42.1 + a, 44.1, min(42.1 + a + 2, 63.8), l)
    for t in list(b.GetDrawings()):
        if isinstance(t, pcbnew.PCB_TEXT) and t.GetLayer() == pcbnew.F_SilkS: blocks.append(bbox_mm(t.GetBoundingBox()))
    place_refs(b, blocks)
    filler = pcbnew.ZONE_FILLER(b); filler.Fill(b.Zones())
    stitch(b, gnd); filler.Fill(b.Zones())
    pcbnew.SaveBoard(path, b)
    b.BuildConnectivity(); print('finished, unconnected', b.GetConnectivity().GetUnconnectedCount(False))
