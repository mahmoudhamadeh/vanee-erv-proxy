import sys, re
sys.path.insert(0,'.')
import pcbnew
from sexp import parse, find
def import_ses(board, ses_path):
    S = parse(open(ses_path).read())[0]
    routes = find(S, 'routes')[0]
    res = find(routes, 'resolution')[0]
    scale = {'um': 1e-3, 'mm': 1.0, 'mil': 0.0254, 'inch': 25.4}[str(res[1])] / float(res[2])   # unit -> mm
    nets = board.GetNetsByName()
    # remove old tracks
    for t in list(board.GetTracks()): board.Remove(t)
    layers = {'F.Cu': pcbnew.F_Cu, 'B.Cu': pcbnew.B_Cu}
    n_seg = n_via = 0
    def pt(x, y): return pcbnew.VECTOR2I(pcbnew.FromMM(float(x) * scale), pcbnew.FromMM(-float(y) * scale))
    for net in find(find(routes, 'network_out')[0], 'net'):
        ni = nets[str(net[1])] if nets.has_key(str(net[1])) else None
        for w in find(net, 'wire'):
            p = find(w, 'path')[0]
            layer, width = layers[str(p[1])], float(p[2]) * scale
            xy = p[3:]
            pts = [pt(xy[i], xy[i+1]) for i in range(0, len(xy), 2)]
            for a, b in zip(pts, pts[1:]):
                t = pcbnew.PCB_TRACK(board); t.SetStart(a); t.SetEnd(b); t.SetLayer(layer)
                t.SetWidth(pcbnew.FromMM(width)); t.SetNet(ni); board.Add(t); n_seg += 1
        for v in find(net, 'via'):
            m = re.search(r'_(\d+):(\d+)_um', str(v[1]))
            dia, drill = (int(m.group(1)) / 1000, int(m.group(2)) / 1000) if m else (0.8, 0.4)
            via = pcbnew.PCB_VIA(board); via.SetPosition(pt(v[2], v[3])); via.SetWidth(pcbnew.FromMM(dia))
            via.SetDrill(pcbnew.FromMM(drill)); via.SetNet(ni); via.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); board.Add(via); n_via += 1
    return n_seg, n_via
if __name__ == '__main__':
    b = pcbnew.LoadBoard(sys.argv[1])
    print('segments/vias', import_ses(b, sys.argv[2]))
    b.BuildConnectivity()
    print('unrouted', b.GetConnectivity().GetUnconnectedCount(False))
    pcbnew.SaveBoard(sys.argv[1], b)
