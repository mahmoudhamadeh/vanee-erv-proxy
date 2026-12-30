"""
Parametric B-Rep CAD Generator & Verification Suite — ERV Proxy Rev2 Enclosure (PLA+)
Reuses the proven V2 Screw-Fastened Rounded Cuboid Case Architecture (75.0 x 73.3 x 24.6 mm,
4x H1-H4 thick-base pre-drilled PLA+ stems + 4x M2.2/M2.3 x 10 mm sunk rear screws), adapted
specifically to the `erv_proxy_rev2` KiCad Gerber layout:

Key Customizations from Gerbers:
  1. No SMA antenna hole (+Y wall 100% solid & smooth) and no USB-C hole.
  2. Split -Y Wire-Entry U-Slot (X = 7.80..56.80 mm, 49.0 mm wide, up to Z = +8.80 mm) aligned
     to J1 (4P), J2 (4P), and J3 (2P) 3.50 mm screw terminal blocks, closed flush from behind
     (Z = -6.40..+1.80 mm) by an integrated Wall Base tongue so the Front Cover can be installed
     or removed anytime without disconnecting any of the 10 terminal wires!
  3. Dual Ø3.20 mm Front LED Viewing Holes + Internal Anti-Bleed Binocular Light-Shroud Tubes
     centered at exact Gerber coordinates:
       - D3 (PWR):    (X = 47.37 mm, Y = 56.70 mm)
       - D4 (BYPASS): (X = 47.37 mm, Y = 51.30 mm)
"""

from __future__ import annotations
import json
from dataclasses import dataclass
from pathlib import Path

from build123d import (
    Align,
    Axis,
    Box,
    BuildPart,
    BuildSketch,
    Circle,
    Compound,
    Cone,
    Cylinder,
    Locations,
    Mode,
    Part,
    Plane,
    Polygon,
    Pos,
    Rectangle,
    RectangleRounded,
    chamfer,
    export_step,
    export_stl,
    extrude,
    fillet,
)


@dataclass
class ErvEnclosureParams:
    # Exact ERV Proxy Rev2 PCB Outline in Enclosure Coordinates (H3=(4,4), H2=(62,62))
    # KiCad offset: X_enc = X_kicad - 99.50, Y_enc = Y_kicad + 114.50
    pcb_x_min: float = 0.50
    pcb_x_max: float = 65.50       # 65.00 mm wide
    pcb_y_min: float = 0.30
    pcb_y_max: float = 64.50       # 64.20 mm tall
    pcb_t: float = 1.60
    pcb_corner_r: float = 2.50
    hole_dia: float = 3.20

    # Z-Stackup relative to B.Cu (Z = 0.00) — Identical to proven V2 case
    z_wall: float = -6.40          # Wall-facing back surface of Base (VHB side)
    z_cover_rim: float = -6.00     # Rear rim of Cover (0.40 mm shadow setback from wall)
    z_base_floor: float = -4.20    # Inner floor of Base (4.20 mm clear below B.Cu)
    z_ceiling: float = 15.60       # Inner ceiling of Cover (14.00 mm clear above F.Cu)
    z_front: float = 18.20         # Exterior front face of Cover (2.60 mm roof)

    # X / Y Exterior & Interior Boundaries — Identical to proven V2 case
    x_ext_min: float = -4.50
    x_ext_max: float = 70.50       # 75.00 mm wide
    y_ext_min: float = -4.30
    y_ext_max: float = 69.00       # 73.30 mm tall

    x_int_min: float = -1.50
    x_int_max: float = 67.50       # 3.00 mm solid side walls
    y_int_min: float = -1.90       # 2.40 mm bottom wall
    y_int_max: float = 66.50       # 2.50 mm solid top wall

    r_ext_xy: float = 6.50
    r_int_xy: float = 3.50
    r_front_fillet: float = 3.20

    # Terminal Wire Split U-Slot (-Y Wall, spanning J1=8.45..23.05, J2=24.45..39.05, J3=48.45..56.05)
    slot_x_min: float = 7.80
    slot_x_max: float = 56.80      # 49.00 mm wide opening
    slot_z_top: float = 8.80       # +7.20 mm above F.Cu (+1.60)
    slot_top_r: float = 2.20       # Rounded upper corners of wire window
    tongue_z_top: float = 1.80     # Wall Base flush closing lip rises to +0.20 mm above F.Cu
    tongue_xy_gap: float = 0.15    # Per-side slip clearance for effortless Cover removal

    # Dual Status LED Viewing Holes & Internal Anti-Bleed Light Shrouds (Exact Gerber Centers)
    led_x: float = 47.37
    led_pwr_y: float = 56.70       # D3 (PWR)
    led_byp_y: float = 51.30       # D4 (BYPASS)
    led_hole_dia: float = 3.20     # Front viewing bore
    led_shroud_od: float = 5.20    # 1.00 mm opaque wall; clears the standing resistors R16 and R17
    led_shroud_z_bot: float = 7.60 # Hovers +6.00 mm above F.Cu right around Ø3mm THT LED domes

    # Proven V2 PLA+ Screw Stem & Sunk Counterbore Specs (Verified by user test coupon!)
    screw_major_od: float = 2.28
    screw_shank_len: float = 9.80
    screw_head_od: float = 3.90
    screw_head_h: float = 1.70

    stem_tip_od: float = 5.80
    stem_base_od: float = 8.40     # Clears C1 electrolytic cap at (4.50, 54.50) with positive air gap!
    pilot_bore_dia: float = 2.12
    pilot_leadin_dia: float = 2.46
    pilot_depth: float = 8.20

    cbore_dia: float = 5.40
    cbore_depth: float = 3.80
    base_clear_dia: float = 2.65

    @property
    def hole_pts(self) -> list[tuple[float, float]]:
        return [(4.00, 4.00), (62.00, 4.00), (4.00, 62.00), (62.00, 62.00)]


def build_reference_erv_pcba(p: ErvEnclosureParams) -> Part:
    """Build accurate 3D reference PCBA of `erv_proxy_rev2` from exact KiCad Gerber coordinates."""
    parts: list[Part] = []

    pcb_w = p.pcb_x_max - p.pcb_x_min
    pcb_h = p.pcb_y_max - p.pcb_y_min
    pcb_cx = 0.5 * (p.pcb_x_min + p.pcb_x_max)
    pcb_cy = 0.5 * (p.pcb_y_min + p.pcb_y_max)

    # 1. FR-4 PCB (65.0 x 64.2 x 1.60 mm, R2.50 corners, 4x Ø3.20 mm NPTH holes at (4,4)..(62,62))
    with BuildPart() as pcb_bp:
        with BuildSketch(Plane.XY):
            with Locations((pcb_cx, pcb_cy)):
                RectangleRounded(pcb_w, pcb_h, p.pcb_corner_r)
        extrude(amount=p.pcb_t)
        with BuildSketch(Plane.XY):
            with Locations(p.hole_pts):
                Circle(p.hole_dia / 2.0)
        extrude(amount=p.pcb_t, mode=Mode.SUBTRACT)
    parts.append(pcb_bp.part)

    # 2. Screw Terminal Blocks J1 (4P), J2 (4P), J3 (2P) — 3.50 mm pitch, ~9.2 mm tall, wire mouths -Y
    terminals = [
        (7.95, 22.55, 0.90, 8.50, 9.20),   # J1: 12V GND A B
        (23.25, 37.85, 0.90, 8.50, 9.20),  # J2: 12V GND A B
        (49.45, 57.05, 0.90, 8.50, 9.20),  # J3: ~ J3 ~
    ]
    for x0, x1, y0, y1, h in terminals:
        parts.append(Pos(0.5 * (x0 + x1), 0.5 * (y0 + y1), p.pcb_t + 0.5 * h) * Box(x1 - x0, y1 - y0, h))
        # Underside solder tails (-1.8 mm)
        parts.append(Pos(0.5 * (x0 + x1), 5.30, -0.90) * Box((x1 - x0) - 2.0, 2.20, 1.80))

    # 3. D3 (PWR) & D4 (BYPASS) Ø3.0 mm THT LEDs (~5.6 mm dome height above F.Cu)
    for ly in (p.led_pwr_y, p.led_byp_y):
        led_base = Pos(p.led_x, ly, p.pcb_t) * Cylinder(1.90, 1.0, align=(Align.CENTER, Align.CENTER, Align.MIN))
        led_body = Pos(p.led_x, ly, p.pcb_t + 1.0) * Cylinder(1.50, 4.5, align=(Align.CENTER, Align.CENTER, Align.MIN))
        parts.append(led_base + led_body)
        parts.append(Pos(p.led_x, ly, -0.90) * Box(3.2, 1.5, 1.80))

    # 4. U1 (XIAO ESP32-C6 at X=23.6..41.4, Y=41.3..64.5, ~7.0 mm tall)
    parts.append(Pos(32.5, 52.9, p.pcb_t + 3.5) * Box(17.8, 23.2, 7.0))
    parts.append(Pos(32.5, 53.0, -0.90) * Box(16.5, 19.0, 1.80))

    # 5. U2 (12V->5V DC-DC converter, X=1.2..13.2, Y=39.0..48.0, ~10.5 mm tall)
    parts.append(Pos(7.1, 43.5, p.pcb_t + 5.25) * Box(12.0, 9.0, 10.5))

    # 6. Relays K3, K1, K2 (Y=10.3..20.7, ~10.5 mm with sockets) + U3, U4, U5 DIP-8 optos/transceivers (~5.0 mm)
    for kx in (14.3, 26.0, 37.7):
        parts.append(Pos(kx, 15.5, p.pcb_t + 5.25) * Box(10.6, 10.4, 10.5))
    parts.append(Pos(11.8, 33.8, p.pcb_t + 2.5) * Box(10.4, 10.6, 5.0))  # U3
    parts.append(Pos(52.6, 34.3, p.pcb_t + 2.5) * Box(10.4, 10.6, 5.0))  # U4
    parts.append(Pos(56.8, 20.1, p.pcb_t + 2.5) * Box(8.2, 10.4, 5.0))   # U5

    # 7. Electrolytic Caps C1 (5.0, 54.9), C2 (16.1, 49.3) & C7 (24.1, 34.1) (~11.0 mm tall) + F1 + Jumpers JP1/JP2 (~8.5 mm)
    parts.append(Pos(5.0, 54.9, p.pcb_t) * Cylinder(3.15, 11.0, align=(Align.CENTER, Align.CENTER, Align.MIN)))
    parts.append(Pos(24.1, 34.1, p.pcb_t) * Cylinder(2.5, 11.0, align=(Align.CENTER, Align.CENTER, Align.MIN)))
    parts.append(Pos(16.1, 49.3, p.pcb_t) * Cylinder(3.15, 9.0, align=(Align.CENTER, Align.CENTER, Align.MIN)))
    parts.append(Pos(12.6, 59.5, p.pcb_t + 3.5) * Box(7.8, 5.2, 7.0))    # F1
    parts.append(Pos(6.3, 24.4, p.pcb_t + 4.25) * Box(3.0, 5.5, 8.5))    # JP1
    parts.append(Pos(63.3, 31.9, p.pcb_t + 4.25) * Box(3.0, 5.5, 8.5))   # JP2
    parts.append(Pos(63.1, 49.35, p.pcb_t + 4.25) * Box(2.54, 15.3, 8.5))  # J4 (optional header)

    # 8. Standing axial parts, body plus the lead loop on top: resistors next to the LEDs, surge clamps
    for rx, ry in ((51.50, 56.70), (51.50, 51.30), (57.30, 51.90), (57.30, 45.90)):
        parts.append(Pos(rx, ry, p.pcb_t) * Cylinder(1.25, 9.0, align=(Align.CENTER, Align.CENTER, Align.MIN)))
    for dx, dy in ((20.00, 61.64), (2.60, 14.36), (6.90, 14.36), (42.64, 8.10), (42.64, 3.90), (63.30, 14.38)):
        parts.append(Pos(dx, dy, p.pcb_t) * Cylinder(1.80, 11.0, align=(Align.CENTER, Align.CENTER, Align.MIN)))

    pcba = parts[0]
    for sub in parts[1:]:
        pcba = pcba + sub
    return pcba


def build_installed_screws(p: ErvEnclosureParams) -> Part:
    z_seat = p.z_wall + p.cbore_depth
    screws: list[Part] = []
    for hx, hy in p.hole_pts:
        head = Pos(hx, hy, z_seat - p.screw_head_h) * Cylinder(
            p.screw_head_od / 2.0, p.screw_head_h, align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        shank = Pos(hx, hy, z_seat) * Cylinder(
            p.screw_major_od / 2.0, p.screw_shank_len - 1.20, align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        tip = Pos(hx, hy, z_seat + p.screw_shank_len - 1.20) * Cone(
            p.screw_major_od / 2.0, 0.25, 1.20, align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        screws.append(head + shank + tip)
    out = screws[0]
    for s in screws[1:]:
        out = out + s
    return out


def build_front_cover(p: ErvEnclosureParams) -> Part:
    """
    Build the ERV Proxy Rev2 Seamless Rounded Cuboid Front Cover:
      - Identical outer cuboid & 4x thick-base pre-drilled PLA+ stems as V2
      - Solid +Y wall (no antenna hole), no USB-C hole
      - Open-backed Split U-Slot on -Y wall (X = 7.80..56.80, Z = -6.00..+8.80, R2.2 upper corners)
      - Dual Ø3.20 mm LED viewing holes + internal anti-bleed binocular light-shroud tubes at D3 & D4
    """
    ext_w = p.x_ext_max - p.x_ext_min
    ext_h = p.y_ext_max - p.y_ext_min
    ext_cx = 0.5 * (p.x_ext_min + p.x_ext_max)
    ext_cy = 0.5 * (p.y_ext_min + p.y_ext_max)
    total_z = p.z_front - p.z_cover_rim

    # 1. Outer Rounded Rectangular Cuboid Blank
    with BuildPart() as outer_bp:
        with BuildSketch(Plane.XY.offset(p.z_cover_rim)):
            with Locations((ext_cx, ext_cy)):
                RectangleRounded(ext_w, ext_h, p.r_ext_xy)
        extrude(amount=total_z)
        top_face = outer_bp.faces().sort_by(Axis.Z)[-1]
        fillet(top_face.edges(), radius=p.r_front_fillet)
        bot_face = outer_bp.faces().sort_by(Axis.Z)[0]
        chamfer(bot_face.edges(), length=0.40)
    cover = outer_bp.part

    # 2. Main Interior Cavity (Z = z_cover_rim to z_ceiling, with 1.4mm x 45° ceiling corbel)
    int_w = p.x_int_max - p.x_int_min
    int_h = p.y_int_max - p.y_int_min
    int_cx = 0.5 * (p.x_int_min + p.x_int_max)
    int_cy = 0.5 * (p.y_int_min + p.y_int_max)
    cav_z = p.z_ceiling - p.z_cover_rim

    with BuildPart() as cav_bp:
        with BuildSketch(Plane.XY.offset(p.z_cover_rim - 0.1)):
            with Locations((int_cx, int_cy)):
                RectangleRounded(int_w, int_h, p.r_int_xy)
        extrude(amount=cav_z + 0.1)
        top_cav_face = cav_bp.faces().sort_by(Axis.Z)[-1]
        chamfer(top_cav_face.edges(), length=1.40)
    cover = cover - cav_bp.part

    # 3. Rear Base-Registration Rabbet (Z = z_cover_rim to -3.80, stepping inward at 45° to -3.05)
    rab_x_min, rab_x_max = -2.65, 68.65
    rab_y_min, rab_y_max = -2.50, 67.10
    rab_w = rab_x_max - rab_x_min
    rab_h = rab_y_max - rab_y_min
    rab_cx = 0.5 * (rab_x_min + rab_x_max)
    rab_cy = 0.5 * (rab_y_min + rab_y_max)

    with BuildPart() as rab_bp:
        with BuildSketch(Plane.XY.offset(p.z_cover_rim - 0.1)):
            with Locations((rab_cx, rab_cy)):
                RectangleRounded(rab_w, rab_h, 4.30)
        extrude(amount=(-3.05) - (p.z_cover_rim - 0.1))
        rab_top = rab_bp.faces().sort_by(Axis.Z)[-1]
        chamfer(rab_top.edges(), length=0.75)
    cover = cover - rab_bp.part

    # 4. Self-Centering PCB X-Guide & +Y-Guide Ribs tailored to 65.0 x 64.2 mm ERV PCB
    #    PCB spans X = [0.50..65.50], Y = [0.30..64.50] -> guides at X = +0.25 / +65.75 & Y = +64.75
    pts_xguide_l = [
        (-1.55, -1.60),
        (0.25, 0.20),
        (0.25, 1.55),
        (-1.55, 3.35),
    ]
    pts_xguide_r = [(66.00 - x, z) for (x, z) in pts_xguide_l]
    with BuildPart() as xgl:
        with BuildSketch(Plane.XZ.offset(-24.0)):
            Polygon(*pts_xguide_l, align=None)
        extrude(amount=-18.0)
    with BuildPart() as xgr:
        with BuildSketch(Plane.XZ.offset(-24.0)):
            Polygon(*pts_xguide_r, align=None)
        extrude(amount=-18.0)

    pts_yguide_top = [
        (66.55, -1.60),
        (64.75, 0.20),
        (64.75, 1.55),
        (66.55, 3.35),
    ]
    with BuildPart() as ygt:
        with BuildSketch(Plane.YZ.offset(24.0)):
            Polygon(*pts_yguide_top, align=None)
        extrude(amount=18.0)
    cover = cover + xgl.part + xgr.part + ygt.part

    # 5. Four Heavy-Duty Thick-Base Pre-Drilled PLA+ Screw Stems Closing on F.Cu (H1-H4)
    z_stem_tip = p.pcb_t + 0.02
    z_flare_start = 3.20
    z_stem_top = p.z_ceiling + 0.20

    for hx, hy in p.hole_pts:
        tip_cyl = Pos(hx, hy, z_stem_tip) * Cylinder(
            p.stem_tip_od / 2.0, z_flare_start - z_stem_tip, align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        flare_cone = Pos(hx, hy, z_flare_start) * Cone(
            p.stem_tip_od / 2.0, p.stem_base_od / 2.0, z_stem_top - z_flare_start,
            align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        stem_solid = tip_cyl + flare_cone

        x_wall = p.x_int_min - 0.30 if hx < 33.0 else p.x_int_max + 0.30
        y_wall = p.y_int_min - 0.30 if hy < 33.0 else p.y_int_max + 0.30

        dx_span = abs(hx - x_wall)
        pts_bx = [
            (hx, 3.60),
            (x_wall, 3.60 + dx_span),
            (x_wall, z_stem_top),
            (hx, z_stem_top),
        ]
        with BuildPart() as bx_bp:
            with BuildSketch(Plane.XZ.offset(-(hy - 1.60))):
                Polygon(*pts_bx, align=None)
            extrude(amount=-3.20)

        dy_span = abs(hy - y_wall)
        pts_by = [
            (hy, 3.60),
            (y_wall, 3.60 + dy_span),
            (y_wall, z_stem_top),
            (hy, z_stem_top),
        ]
        with BuildPart() as by_bp:
            with BuildSketch(Plane.YZ.offset(hx - 1.60)):
                Polygon(*pts_by, align=None)
            extrude(amount=3.20)

        cover = cover + stem_solid + bx_bp.part + by_bp.part

        leadin_h = 0.75
        cyl_h = p.pilot_depth - leadin_h - (p.pilot_bore_dia / 2.0)
        pilot_funnel = Pos(hx, hy, z_stem_tip - 0.05) * Cone(
            p.pilot_leadin_dia / 2.0, p.pilot_bore_dia / 2.0, leadin_h + 0.05,
            align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        pilot_shaft = Pos(hx, hy, z_stem_tip + leadin_h) * Cylinder(
            p.pilot_bore_dia / 2.0, cyl_h, align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        pilot_tip = Pos(hx, hy, z_stem_tip + leadin_h + cyl_h) * Cone(
            p.pilot_bore_dia / 2.0, 0.02, p.pilot_bore_dia / 2.0,
            align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        cover = cover - pilot_funnel - pilot_shaft - pilot_tip

    # 6. Dual Internal Anti-Bleed Binocular Light-Shroud Tubes + Ø3.20 mm Front LED Viewing Holes
    #    D3 (PWR) at (47.37, 56.70) and D4 (BYPASS) at (47.37, 51.30)
    shroud_h = (p.z_ceiling + 0.20) - p.led_shroud_z_bot
    for ly in (p.led_pwr_y, p.led_byp_y):
        shroud_cyl = Pos(p.led_x, ly, p.led_shroud_z_bot) * Cylinder(
            p.led_shroud_od / 2.0, shroud_h, align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        # Ceiling root reinforcement cone (Ø6.8 -> Ø5.2 over top 1.2 mm)
        shroud_root = Pos(p.led_x, ly, p.z_ceiling - 1.20) * Cone(
            p.led_shroud_od / 2.0, (p.led_shroud_od + 1.60) / 2.0, 1.25,
            align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        cover = cover + shroud_cyl + shroud_root

    for ly in (p.led_pwr_y, p.led_byp_y):
        # Main Ø3.20 mm light-pipe viewing bore all the way through shroud & +Z front roof
        led_bore = Pos(p.led_x, ly, p.led_shroud_z_bot - 0.10) * Cylinder(
            p.led_hole_dia / 2.0, (p.z_front - p.led_shroud_z_bot) + 0.30,
            align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        # Lower entry funnel (Ø4.20 -> Ø3.20 over bottom 1.20 mm) to capture wide LED cone without touching dome
        led_dome_flare = Pos(p.led_x, ly, p.led_shroud_z_bot - 0.05) * Cone(
            4.20 / 2.0, p.led_hole_dia / 2.0, 1.25,
            align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        # Crisp 0.35 mm x 45° jewel bevel on exterior +Z roof for wide-angle visibility
        led_top_bevel = Pos(p.led_x, ly, p.z_front - 0.35) * Cone(
            p.led_hole_dia / 2.0, (p.led_hole_dia + 0.70) / 2.0, 0.40,
            align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        cover = cover - led_bore - led_dome_flare - led_top_bevel

    # 7. Split U-Slot Wire Opening on -Y Wall (X = 7.80..56.80, Z = z_cover_rim..+8.80, R2.2 top corners)
    #    Cut from z_cover_rim - 2.0 up to slot_z_top so bottom is completely open for drop-over wiring,
    #    while top arch has clean R2.20 mm rounded corners + 0.55 mm wire-safe exterior bevel!
    slot_w = p.slot_x_max - p.slot_x_min
    slot_cx = 0.5 * (p.slot_x_min + p.slot_x_max)
    u_bot_z = p.z_cover_rim - 3.00  # Extend rounded rect below rim so bottom corners lie outside part!
    u_h = p.slot_z_top - u_bot_z
    u_cz = 0.5 * (u_bot_z + p.slot_z_top)

    with BuildPart() as uslot_bp:
        with BuildSketch(Plane.XZ.offset(-(p.y_ext_min - 0.50))):
            with Locations((slot_cx, u_cz)):
                RectangleRounded(slot_w, u_h, p.slot_top_r)
        extrude(amount=-(p.y_int_min - p.y_ext_min + 1.20))
    cover = cover - uslot_bp.part

    # Smooth 0.55 mm x 45° exterior wire-chafe relief bevel around the U-slot on Y = y_ext_min
    from build123d import loft
    with BuildPart() as ubevel_bp:
        with BuildSketch(Plane.XZ.offset(-p.y_ext_min)):
            with Locations((slot_cx, u_cz)):
                RectangleRounded(slot_w + 1.10, u_h + 1.10, p.slot_top_r + 0.55)
        with BuildSketch(Plane.XZ.offset(-(p.y_ext_min + 0.55))):
            with Locations((slot_cx, u_cz)):
                RectangleRounded(slot_w, u_h, p.slot_top_r)
        loft()
    cover = cover - ubevel_bp.part

    return cover


def build_wall_base(p: ErvEnclosureParams) -> Part:
    """
    Build the ERV Proxy Rev2 Wall Base Plate:
      - Identical continuous VHB rear plate + 4x sunk-screw counterbored standoffs as V2
      - Integrated Flush Wire-Dam Tongue along -Y (X = 7.95..56.65, Y = -4.30..-1.90, Z = -6.40..+1.80)
        that slides cleanly into the Cover's U-slot and closes its lower section flush with the exterior
        -Y wall while leaving the 49.0 x 7.0 mm wire window (Z = +1.80..+8.80) right at J1-J3!
    """
    bx_min, bx_max = -2.50, 68.50
    by_min, by_max = -2.35, 66.95
    bw = bx_max - bx_min
    bh = by_max - by_min
    bcx = 0.5 * (bx_min + bx_max)
    bcy = 0.5 * (by_min + by_max)
    floor_h = p.z_base_floor - p.z_wall

    # 1. Solid Continuous Base Floor Plate + Perimeter Pilot Rim
    with BuildPart() as plate_bp:
        with BuildSketch(Plane.XY.offset(p.z_wall)):
            with Locations((bcx, bcy)):
                RectangleRounded(bw, bh, 4.15)
        extrude(amount=floor_h)
        bot_f = plate_bp.faces().sort_by(Axis.Z)[0]
        chamfer(bot_f.edges(), length=0.35)
    base = plate_bp.part

    with BuildPart() as rim_bp:
        with BuildSketch(Plane.XY.offset(p.z_base_floor)):
            with Locations((bcx, bcy)):
                RectangleRounded(bw, bh, 4.15)
            with Locations((bcx, bcy)):
                RectangleRounded(bw - 3.60, bh - 3.60, 2.50, mode=Mode.SUBTRACT)
        extrude(amount=0.85)
        top_r = rim_bp.faces().sort_by(Axis.Z)[-1]
        chamfer(top_r.edges(), length=0.40)
    base = base + rim_bp.part

    # 2. Integrated Flush -Y Wire-Dam Closing Tongue (X = 7.95..56.65, Y = -4.30..-1.90, Z = -6.40..+1.80)
    #    - 0.15 mm slip-fit clearance on ±X sides inside the Cover's X = 7.80..56.80 U-slot
    #    - Inner face stops at Y = -1.90 (2.20 mm clear of PCB Y = +0.30 edge!)
    #    - Smooth 0.55 mm x 45° wire-safe rounded sill on top (+Z = +1.80) and 0.35 mm elephant-foot chamfer at Z_wall!
    tx0 = p.slot_x_min + p.tongue_xy_gap   # 7.95 mm
    tx1 = p.slot_x_max - p.tongue_xy_gap   # 56.65 mm
    tw = tx1 - tx0                         # 48.70 mm
    tcx = 0.5 * (tx0 + tx1)

    pts_tongue_yz = [
        (p.y_ext_min + 0.35, p.z_wall),            # (-3.95, -6.40) bottom elephant-foot relief
        (p.y_ext_min, p.z_wall + 0.35),            # (-4.30, -6.05) flush with Cover exterior -Y wall!
        (p.y_ext_min, p.tongue_z_top - 0.55),      # (-4.30, +1.25)
        (p.y_ext_min + 0.55, p.tongue_z_top),      # (-3.75, +1.80) smooth 45° outer wire sill bevel
        (p.y_int_min - 0.45, p.tongue_z_top),      # (-2.35, +1.80) top sill
        (p.y_int_min, p.tongue_z_top - 0.45),      # (-1.90, +1.35) smooth 45° inner wire bevel
        (p.y_int_min, p.z_base_floor),             # (-1.90, -4.20) merges into Base plate!
        (-0.50, p.z_base_floor),                   # tie solidly into Base interior floor
        (-0.50, p.z_wall),
    ]
    with BuildPart() as tongue_bp:
        with BuildSketch(Plane.YZ.offset(tx0)):
            Polygon(*pts_tongue_yz, align=None)
        extrude(amount=tw)
    base = base + tongue_bp.part

    # 3. Four Reinforced Corner Standoff Columns (Z = -4.20 up to B.Cu = 0.00 mm)
    for hx, hy in p.hole_pts:
        lower_col = Pos(hx, hy, p.z_base_floor) * Cylinder(
            8.80 / 2.0, 1.80, align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        upper_taper = Pos(hx, hy, -2.40) * Cone(
            8.80 / 2.0, p.stem_tip_od / 2.0, 1.60, align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        top_pad = Pos(hx, hy, -0.80) * Cylinder(
            p.stem_tip_od / 2.0, 0.80, align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        base = base + lower_col + upper_taper + top_pad

    # 4. Subtract 4x Sunk-Screw Counterbores + 2-Layer Sequential Support-Free Bridge + Ø2.65 mm Clearance Holes
    z_seat = p.z_wall + p.cbore_depth
    for hx, hy in p.hole_pts:
        cb_chamfer = Pos(hx, hy, p.z_wall - 0.05) * Cone(
            (p.cbore_dia + 0.90) / 2.0, p.cbore_dia / 2.0, 0.50,
            align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        cb_main = Pos(hx, hy, p.z_wall) * Cylinder(
            p.cbore_dia / 2.0, p.cbore_depth, align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        bridge_1 = Pos(hx, hy, z_seat + 0.10) * Box(p.cbore_dia, p.base_clear_dia, 0.22)
        bridge_2 = Pos(hx, hy, z_seat + 0.30) * Box(p.base_clear_dia, p.base_clear_dia, 0.22)
        clr_bore = Pos(hx, hy, z_seat) * Cylinder(
            p.base_clear_dia / 2.0, (0.05 - z_seat), align=(Align.CENTER, Align.CENTER, Align.MIN)
        )
        base = base - cb_chamfer - cb_main - bridge_1 - bridge_2 - clr_bore

    # 5. Directional Orientation Arrow Marker on Inner Base Floor (+Y = Top / Away from J1-J3)
    arrow_pts = [
        (33.0, 56.0),
        (29.0, 50.0),
        (31.3, 50.0),
        (31.3, 44.0),
        (34.7, 44.0),
        (34.7, 50.0),
        (37.0, 50.0),
    ]
    with BuildPart() as arr_bp:
        with BuildSketch(Plane.XY.offset(p.z_base_floor)):
            Polygon(*arrow_pts, align=None)
        extrude(amount=0.45)
    base = base + arr_bp.part

    return base


def orient_for_printing(cover: Part, base: Part, p: ErvEnclosureParams) -> tuple[Part, Part]:
    cover_print = Pos(0.0, 0.0, -p.z_cover_rim) * cover
    base_print = Pos(0.0, 0.0, -p.z_wall) * base
    return cover_print, base_print


def verify_assembly(cover: Part, base: Part, pcba: Part, p: ErvEnclosureParams) -> dict:
    clash_cover_pcba = cover & pcba
    clash_base_pcba = base & pcba
    clash_cover_base = cover & base

    def vol(shape) -> float:
        if shape is None:
            return 0.0
        if hasattr(shape, "volume"):
            return float(shape.volume)
        return float(sum(s.volume for s in shape.solids()))

    v_cp = vol(clash_cover_pcba)
    v_bp = vol(clash_base_pcba)
    v_cb = vol(clash_cover_base)

    # Also verify straight 0-deg vertical drop-on of Cover over Base + wired PCBA (Z shift +5, +10, +18 mm)!
    drop_clashes = []
    for dz in (0.0, 3.0, 8.0, 15.0):
        cov_lifted = Pos(0, 0, dz) * cover
        c1 = vol(cov_lifted & pcba)
        c2 = vol(cov_lifted & base)
        drop_clashes.append({"lift_dz_mm": dz, "clash_mm3": round(c1 + c2, 5)})

    z_seat = p.z_wall + p.cbore_depth
    head_sunk_recess = (z_seat - p.screw_head_h) - p.z_wall
    thread_engagement = p.screw_shank_len - ((0.0 - z_seat) + p.pcb_t)

    return {
        "project": "ERV Proxy Rev2 — Screw-Fastened Enclosure (Split Wire U-Slot + Dual LED Shrouds)",
        "exterior_dimensions_mm": {
            "width_x": round(p.x_ext_max - p.x_ext_min, 2),
            "height_y": round(p.y_ext_max - p.y_ext_min, 2),
            "depth_z": round(p.z_front - p.z_wall, 2),
            "corner_radius_xy": p.r_ext_xy,
            "front_edge_fillet": p.r_front_fillet,
        },
        "clash_volumes_mm3": {
            "cover_vs_pcba": round(v_cp, 5),
            "base_vs_pcba": round(v_bp, 5),
            "cover_vs_base_settled": round(v_cb, 5),
        },
        "vertical_drop_on_check": drop_clashes,
        "wire_slot_and_led_interfaces_mm": {
            "j1_j3_wire_window_x_span": [p.slot_x_min, p.slot_x_max],
            "j1_j3_wire_window_width": round(p.slot_x_max - p.slot_x_min, 2),
            "j1_j3_wire_window_clear_height_z": round(p.slot_z_top - p.tongue_z_top, 2),
            "base_tongue_xy_slip_clearance": p.tongue_xy_gap,
            "d3_pwr_led_center_xy": [p.led_x, p.led_pwr_y],
            "d4_bypass_led_center_xy": [p.led_x, p.led_byp_y],
            "led_hole_dia": p.led_hole_dia,
            "led_shroud_od": p.led_shroud_od,
            "led_shroud_bottom_above_fcu": round(p.led_shroud_z_bot - p.pcb_t, 2),
        },
        "screw_joint_metrics_mm": {
            "screw_head_sunk_below_wall": round(head_sunk_recess, 2),
            "active_thread_engagement_in_stem": round(thread_engagement, 2),
            "pilot_bore_cad_dia": p.pilot_bore_dia,
        },
        "part_volumes_cm3": {
            "front_cover_cm3": round(vol(cover) / 1000.0, 2),
            "wall_base_cm3": round(vol(base) / 1000.0, 2),
            "estimated_pla_plus_mass_g_total": round((vol(cover) + vol(base)) * 1.24 / 1000.0, 1),
        },
    }


def main():
    out_dir = Path(__file__).resolve().parent
    p = ErvEnclosureParams()

    print("Building ERV Proxy Rev2 3D B-Rep models (Front Cover, Flush-Tongue Wall Base, ERV PCBA)...")
    pcba = build_reference_erv_pcba(p)
    screws = build_installed_screws(p)
    cover = build_front_cover(p)
    base = build_wall_base(p)

    print("Running 3D OpenCASCADE interference & vertical drop-on verification...")
    report = verify_assembly(cover, base, pcba, p)
    print(json.dumps(report, indent=2))

    for k, v in report["clash_volumes_mm3"].items():
        if v > 1e-3:
            raise RuntimeError(f"Non-zero interference detected in {k}: {v} mm^3!")
    for step in report["vertical_drop_on_check"]:
        if step["clash_mm3"] > 1e-3:
            raise RuntimeError(f"Drop-on clash at dz={step['lift_dz_mm']}: {step['clash_mm3']} mm^3!")

    cover_print, base_print = orient_for_printing(cover, base, p)

    print("Exporting STEP and STL files...")
    export_stl(cover_print, str(out_dir / "erv_front_cover_print_ready.stl"), tolerance=0.02, angular_tolerance=0.05)
    export_stl(base_print, str(out_dir / "erv_wall_base_print_ready.stl"), tolerance=0.02, angular_tolerance=0.05)
    export_stl(pcba, str(out_dir / "erv_reference_pcba.stl"), tolerance=0.03, angular_tolerance=0.08)

    export_step(cover_print, str(out_dir / "erv_front_cover.step"))
    export_step(base_print, str(out_dir / "erv_wall_base.step"))

    full_assy = Compound(children=[cover, base, pcba, screws])
    export_step(full_assy, str(out_dir / "erv_full_assembly_with_pcba.step"))

    (out_dir / "erv_verification_metrics.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print("All ERV Proxy Rev2 CAD exports and verification checks succeeded!")


if __name__ == "__main__":
    main()
