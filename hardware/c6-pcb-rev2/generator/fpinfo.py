import sys; sys.path.insert(0,'.')
import pcbnew
from design import PARTS
FPDIR='/usr/share/kicad/footprints'
def load(fpid):
    lib, name = fpid.split(':')
    path = 'out/erv_proxy.pretty' if lib == 'erv_proxy' else f'{FPDIR}/{lib}.pretty'
    return pcbnew.FootprintLoad(path, name)
if __name__ == '__main__':
    seen=set()
    for ref,(lib_id,val,fp,*_) in PARTS.items():
        if fp in seen: continue
        seen.add(fp)
        f=load(fp)
        bb=f.GetCourtyard(pcbnew.F_CrtYd).BBox() if hasattr(f,'GetCourtyard') else f.GetBoundingBox()
        b=f.GetBoundingBox(False, False)
        pads=[(p.GetNumber(), round(pcbnew.ToMM(p.GetPosition().x),2), round(pcbnew.ToMM(p.GetPosition().y),2)) for p in f.Pads()]
        print(ref, fp.split(':')[1][:45], 'bbox x %.1f..%.1f y %.1f..%.1f' % (pcbnew.ToMM(b.GetLeft()),pcbnew.ToMM(b.GetRight()),pcbnew.ToMM(b.GetTop()),pcbnew.ToMM(b.GetBottom())), pads[:4])
