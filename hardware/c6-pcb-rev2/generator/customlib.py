"""Project-specific symbols and footprint not in the KiCad 7 libraries."""

def _pin(num, name, typ, x, y, ang, length=2.54):
    return (f'      (pin {typ} line (at {x} {y} {ang}) (length {length})\n'
            f'        (name "{name}" (effects (font (size 1.016 1.016))))\n'
            f'        (number "{num}" (effects (font (size 1.016 1.016)))))\n')

def _props(ref, value, fp, desc, ds="~", ref_y=8.89, val_y=-8.89):
    return (f'    (property "Reference" "{ref}" (at 0 {ref_y} 0) (effects (font (size 1.27 1.27))))\n'
            f'    (property "Value" "{value}" (at 0 {val_y} 0) (effects (font (size 1.27 1.27))))\n'
            f'    (property "Footprint" "{fp}" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))\n'
            f'    (property "Datasheet" "{ds}" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))\n'
            f'    (property "ki_description" "{desc}" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))\n')

def aqw(name, form_b, desc=None):
    """2-channel PhotoMOS, DIP-8. LED1 = pins 1(+)/2(-), LED2 = 3(+)/4(-); outputs 8-7 and 6-5."""
    desc = desc or ("PhotoMOS 2 Form B (normally closed), 400 V 100 mA, DIP-8" if form_b
            else "PhotoMOS 2 Form A (normally open), 400 V 100 mA, DIP-8")
    s = f'  (symbol "{name}" (pin_names (offset 0.254)) (in_bom yes) (on_board yes)\n'
    s += _props("K", name, "Package_DIP:DIP-8_W7.62mm_LongPads", desc,
                "https://industry.panasonic.com/global/en/products/control/relay/photomos", 8.89, -8.89)
    s += f'    (symbol "{name}_0_1"\n'
    s += '      (rectangle (start -7.62 6.35) (end 7.62 -6.35) (stroke (width 0.254) (type default)) (fill (type background)))\n'
    for ya in (3.81, -1.27):     # two LEDs (anode at top)
        yk = ya - 2.54
        s += f'      (polyline (pts (xy -5.08 {ya}) (xy -5.08 {yk})) (stroke (width 0) (type default)) (fill (type none)))\n'
        s += f'      (polyline (pts (xy -6.096 {ya-0.762}) (xy -4.064 {ya-0.762}) (xy -5.08 {ya-1.778}) (xy -6.096 {ya-0.762})) (stroke (width 0.254) (type default)) (fill (type outline)))\n'
        s += f'      (polyline (pts (xy -6.096 {ya-1.778}) (xy -4.064 {ya-1.778})) (stroke (width 0.254) (type default)) (fill (type none)))\n'
        s += f'      (polyline (pts (xy -3.556 {ya-1.27}) (xy -1.778 {ya-1.27})) (stroke (width 0) (type default)) (fill (type none)))\n'
    for yt in (3.81, -1.27):     # two switches
        yb = yt - 2.54
        s += f'      (polyline (pts (xy 7.62 {yt}) (xy 3.81 {yt}) (xy 3.81 {yt-0.508})) (stroke (width 0) (type default)) (fill (type none)))\n'
        s += f'      (polyline (pts (xy 7.62 {yb}) (xy 3.81 {yb}) (xy 3.81 {yb+0.508})) (stroke (width 0) (type default)) (fill (type none)))\n'
        if form_b:
            s += f'      (polyline (pts (xy 3.81 {yt-0.508}) (xy 3.302 {yb+0.508})) (stroke (width 0.254) (type default)) (fill (type none)))\n'
        else:
            s += f'      (polyline (pts (xy 3.81 {yt-0.508}) (xy 2.54 {yb+0.762})) (stroke (width 0.254) (type default)) (fill (type none)))\n'
    s += '    )\n'
    s += f'    (symbol "{name}_1_1"\n'
    s += _pin(1, "LED1+", "passive", -10.16, 3.81, 0)
    s += _pin(2, "LED1-", "passive", -10.16, 1.27, 0)
    s += _pin(3, "LED2+", "passive", -10.16, -1.27, 0)
    s += _pin(4, "LED2-", "passive", -10.16, -3.81, 0)
    s += _pin(8, "", "passive", 10.16, 3.81, 180)
    s += _pin(7, "", "passive", 10.16, 1.27, 180)
    s += _pin(6, "", "passive", 10.16, -1.27, 180)
    s += _pin(5, "", "passive", 10.16, -3.81, 180)
    s += '    )\n  )\n'
    return s

XIAO_PINS = [  # pin, name, type, side(L/R), row 0..6 from the USB end (XIAO ESP32-C6)
    (1, "D0/GPIO0", "bidirectional", "L", 0), (2, "D1/GPIO1", "bidirectional", "L", 1),
    (3, "D2/GPIO2", "bidirectional", "L", 2), (4, "D3/GPIO21", "bidirectional", "L", 3),
    (5, "D4/GPIO22", "bidirectional", "L", 4), (6, "D5/GPIO23", "bidirectional", "L", 5),
    (7, "D6/GPIO16", "bidirectional", "L", 6),
    (8, "5V", "power_in", "R", 0), (9, "GND", "power_in", "R", 1), (10, "3V3", "power_out", "R", 2),
    (11, "D10/GPIO18", "bidirectional", "R", 3), (12, "D9/GPIO20", "bidirectional", "R", 4),
    (13, "D8/GPIO19", "bidirectional", "R", 5), (14, "D7/GPIO17", "bidirectional", "R", 6),
]

def xiao():
    name = "XIAO_ESP32C6"
    s = f'  (symbol "{name}" (pin_names (offset 1.016)) (in_bom yes) (on_board yes)\n'
    s += _props("U", "XIAO ESP32-C6", "erv_proxy:XIAO_C6_Direct",
                "Seeed Studio XIAO ESP32-C6 (ceramic antenna), soldered directly on its 2.54 mm male headers",
                "https://wiki.seeedstudio.com/xiao_esp32c6_getting_started/", 11.43, -11.43)
    s += f'    (symbol "{name}_0_1"\n'
    s += '      (rectangle (start -12.7 10.16) (end 12.7 -10.16) (stroke (width 0.254) (type default)) (fill (type background)))\n'
    s += '      (text "USB" (at 0 8.89 0) (effects (font (size 1.016 1.016))))\n'
    s += '    )\n'
    s += f'    (symbol "{name}_1_1"\n'
    for num, nm, typ, side, row in XIAO_PINS:
        y = 7.62 - row * 2.54
        if side == "L":
            s += _pin(num, nm, typ, -15.24, y, 0)
        else:
            s += _pin(num, nm, typ, 15.24, y, 180)
    s += '    )\n  )\n'
    return s

def symbol_lib():
    return ('(kicad_symbol_lib (version 20220914) (generator erv_proxy_gen)\n'
            + aqw("AQW212EH", False, "PhotoMOS 2 Form A (normally open), 60 V 500 mA, DIP-8")
            + aqw("AQW414", True, "Bypass: AQW414 (2 Form B, DIP-8) or two AQY412EH (1 Form B, DIP-4) side by side on the same pads") + xiao() + ')\n')

def xiao_footprint():
    """XIAO ESP32-C6 soldered straight to the board on its two supplied 1x7 male headers (2.54 mm pitch,
    rows 15.24 mm apart, per Seeed's own XIAO-ESP32-C6-DIP footprint). Pin 1 (D0) top-left, USB end at the top,
    ceramic antenna at the bottom end. Pads 1-7 run down the left row, pads 8-14 down the right row (8 = 5V)."""
    lines = ['(footprint "XIAO_C6_Direct" (version 20221018) (generator erv_proxy_gen) (layer "F.Cu")',
             '  (descr "Seeed Studio XIAO ESP32-C6, soldered directly on 2.54 mm male headers, rows 15.24 mm apart. USB at the top, ceramic antenna at the bottom end")',
             '  (tags "XIAO ESP32C6 direct solder")',
             '  (attr through_hole)',
             '  (fp_text reference "REF**" (at 7.62 -5.6) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
             '  (fp_text value "XIAO_C6_Direct" (at 7.62 19.5) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))']
    # module outline 17.8 x 21 mm: USB end 2.93 mm beyond pin 1, antenna end 2.805 mm beyond pin 7
    x0, x1, y0, y1 = 7.62 - 8.9, 7.62 + 8.9, -2.93, 18.045
    for layer, w in (("F.SilkS", 0.12), ("F.Fab", 0.1)):
        lines.append(f'  (fp_rect (start {x0:.3f} {y0:.3f}) (end {x1:.3f} {y1:.3f}) (stroke (width {w}) (type default)) (fill none) (layer "{layer}"))')
    # USB-C receptacle overhang
    lines.append('  (fp_rect (start 3.12 -4.43) (end 12.12 -2.93) (stroke (width 0.12) (type default)) (fill none) (layer "F.SilkS"))')
    lines.append('  (fp_text user "USB" (at 7.62 -1.6) (layer "F.SilkS") (effects (font (size 0.8 0.8) (thickness 0.12))))')
    lines.append('  (fp_text user "ANT" (at 7.62 16.6) (layer "F.SilkS") (effects (font (size 0.8 0.8) (thickness 0.12))))')
    lines.append('  (fp_text user "XIAO ESP32-C6" (at 7.62 7.62 90) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))')
    # courtyard: the whole module plus the USB plug overhang (nothing may sit under the module)
    lines.append(f'  (fp_rect (start {x0-0.25:.3f} -4.68) (end {x1+0.25:.3f} {y1+0.25:.3f}) (stroke (width 0.05) (type default)) (fill none) (layer "F.CrtYd"))')
    for num, nm, typ, side, row in XIAO_PINS:
        x = 0 if side == "L" else 15.24
        y = row * 2.54
        shape = "rect" if num == 1 else "circle"
        lines.append(f'  (pad "{num}" thru_hole {shape} (at {x} {y:.2f}) (size 1.8 1.8) (drill 1.0) (layers "*.Cu" "*.Mask"))')
        lab = nm.split("/")[0]
        tx = x + (2.2 if side == "L" else -2.2)
        lines.append(f'  (fp_text user "{lab}" (at {tx:.2f} {y:.2f}) (layer "F.Fab") (effects (font (size 0.6 0.6) (thickness 0.1))))')
    lines.append('  (model "${KIPRJMOD}/erv_proxy.pretty/XIAO_ESP32C6.step" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))')
    lines.append(')')
    return '\n'.join(lines) + '\n'

if __name__ == "__main__":
    import os
    os.makedirs("out/erv_proxy.pretty", exist_ok=True)
    open("out/erv_proxy.kicad_sym", "w").write(symbol_lib())
    import glob
    for f in glob.glob("out/erv_proxy.pretty/*.kicad_mod"): os.remove(f)
    open("out/erv_proxy.pretty/XIAO_C6_Direct.kicad_mod", "w").write(xiao_footprint())
    print("ok")
