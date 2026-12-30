// ============================================================================
// Parametric OpenSCAD Source — ERV Proxy Rev2 Rounded Cuboid PLA+ Enclosure
// ============================================================================
// Reuses proven V2 Case Footprint (75.0 x 73.3 x 24.6 mm) & 4x M2.3x10 Sunk Screws:
//   - No antenna hole, no USB-C hole
//   - Split U-slot on -Y wall (X = 7.80..56.80 mm) closed flush by Wall Base lip
//   - 2x Ø3.20 mm LED viewing holes + internal anti-bleed light shrouds at
//     D3 PWR (47.37, 56.70) and D4 BYPASS (47.37, 51.30)
// ============================================================================

/* [Configuration] */
// "cover_print" | "base_print" | "assembly" | "section_led" | "section_terminals"
render_mode = "assembly";

$fn = 72;

/* [Master Dimensions (Assembled Enclosure Datum: H3=(4,4), H2=(62,62))] */
pcb_t        = 1.60;
z_wall       = -6.40;
z_cover_rim  = -6.00;
z_base_floor = -4.20;
z_ceiling    = 15.60;
z_front      = 18.20;

x_ext_min = -4.50;
x_ext_max = 70.50;
y_ext_min = -4.30;
y_ext_max = 69.00;

x_int_min = -1.50;
x_int_max = 67.50;
y_int_min = -1.90;
y_int_max = 66.50;

r_ext_xy = 6.50;
r_int_xy = 3.50;
r_front  = 3.20;

/* [J1-J3 Split Wire U-Slot & Flush Tongue] */
slot_x_min   = 7.80;
slot_x_max   = 56.80;
slot_z_top   = 8.80;
slot_top_r   = 2.20;
tongue_z_top = 1.80;
tongue_gap   = 0.15;

/* [D3 (PWR) & D4 (BYPASS) LED Holes & Anti-Bleed Shrouds] */
led_x          = 47.37;
led_pwr_y      = 56.70;
led_byp_y      = 51.30;
led_hole_d     = 3.20;
led_shroud_od  = 5.20; // Clears the standing resistors R16 and R17
led_shroud_z0  = 7.60;

/* [Proven V2 PLA+ Screw Stem & Counterbore Specs] */
stem_tip_od    = 5.80;
stem_base_od   = 8.40; // Clears C1 cap at (4.50, 54.50) while corner webs provide full root strength
pilot_bore_d   = 2.12;
pilot_leadin_d = 2.46;
pilot_depth    = 8.20;
cbore_d        = 5.40;
cbore_depth    = 3.80;
base_clear_d   = 2.65;

module rrect2d(x0, x1, y0, y1, r) {
    hull() {
        for (x = [x0 + r, x1 - r])
            for (y = [y0 + r, y1 - r])
                translate([x, y]) circle(r = r);
    }
}

module rounded_top_cuboid(x0, x1, y0, y1, z0, z1, r_xy, r_top, c_bot) {
    hull() {
        translate([0, 0, z0])
            linear_extrude(height = 0.01)
                rrect2d(x0 + c_bot, x1 - c_bot, y0 + c_bot, y1 - c_bot, r_xy - c_bot);
        translate([0, 0, z0 + c_bot])
            linear_extrude(height = (z1 - r_top) - (z0 + c_bot))
                rrect2d(x0, x1, y0, y1, r_xy);
        for (x = [x0 + r_xy, x1 - r_xy])
            for (y = [y0 + r_xy, y1 - r_xy])
                translate([x, y, z1 - r_top])
                    rotate_extrude()
                        translate([r_xy - r_top, 0, 0])
                            circle(r = r_top);
    }
}

module front_cover_datum() {
    z_stem_tip = pcb_t + 0.02;
    z_stem_top = z_ceiling + 0.20;

    difference() {
        union() {
            difference() {
                rounded_top_cuboid(x_ext_min, x_ext_max, y_ext_min, y_ext_max,
                                   z_cover_rim, z_front, r_ext_xy, r_front, 0.40);
                hull() {
                    translate([0, 0, z_cover_rim - 0.1])
                        linear_extrude(height = (z_ceiling - 1.40) - (z_cover_rim - 0.1))
                            rrect2d(x_int_min, x_int_max, y_int_min, y_int_max, r_int_xy);
                    translate([0, 0, z_ceiling - 0.01])
                        linear_extrude(height = 0.01)
                            rrect2d(x_int_min + 1.40, x_int_max - 1.40,
                                    y_int_min + 1.40, y_int_max - 1.40, r_int_xy - 1.0);
                }
                hull() {
                    translate([0, 0, z_cover_rim - 0.1])
                        linear_extrude(height = (-3.80) - (z_cover_rim - 0.1))
                            rrect2d(-2.65, 68.65, -2.50, 67.10, 4.30);
                    translate([0, 0, -3.05])
                        linear_extrude(height = 0.01)
                            rrect2d(-1.90, 67.90, -1.75, 66.35, 3.55);
                }
            }

            // Self-centering PCB guides (65.0 x 64.2 mm ERV board)
            translate([0, 42.0, 0])
                rotate([90, 0, 0])
                    linear_extrude(height = 18.0)
                        polygon([[-1.55, -1.60], [0.25, 0.20], [0.25, 1.55], [-1.55, 3.35]]);
            translate([66.00, 24.0, 0])
                mirror([1, 0, 0])
                    rotate([-90, 0, 0])
                        linear_extrude(height = 18.0)
                            polygon([[-1.55, -1.60], [0.25, 0.20], [0.25, 1.55], [-1.55, 3.35]]);
            translate([24.0, 0, 0])
                rotate([90, 0, 90])
                    linear_extrude(height = 18.0)
                        polygon([[66.55, -1.60], [64.75, 0.20], [64.75, 1.55], [66.55, 3.35]]);

            // 4x Flared Thick-Base Screw Stems + Corner Buttress Webs (H1-H4)
            for (pt = [[4.0, 4.0], [62.0, 4.0], [4.0, 62.0], [62.0, 62.0]]) {
                hx = pt[0]; hy = pt[1];
                xw = (hx < 33.0) ? (x_int_min - 0.30) : (x_int_max + 0.30);
                yw = (hy < 33.0) ? (y_int_min - 0.30) : (y_int_max + 0.30);
                translate([hx, hy, z_stem_tip]) cylinder(d = stem_tip_od, h = 3.20 - z_stem_tip);
                translate([hx, hy, 3.20]) cylinder(d1 = stem_tip_od, d2 = stem_base_od, h = z_stem_top - 3.20);
                translate([0, hy + 1.60, 0]) rotate([90, 0, 0]) linear_extrude(height = 3.20)
                    polygon([[hx, 3.60], [xw, 3.60 + abs(hx - xw)], [xw, z_stem_top], [hx, z_stem_top]]);
                translate([hx - 1.60, 0, 0]) rotate([90, 0, 90]) linear_extrude(height = 3.20)
                    polygon([[hy, 3.60], [yw, 3.60 + abs(hy - yw)], [yw, z_stem_top], [hy, z_stem_top]]);
            }

            // 2x Internal Anti-Bleed LED Light-Shroud Tubes (D3 & D4)
            for (ly = [led_pwr_y, led_byp_y]) {
                translate([led_x, ly, led_shroud_z0])
                    cylinder(d = led_shroud_od, h = (z_ceiling + 0.20) - led_shroud_z0);
                translate([led_x, ly, z_ceiling - 1.20])
                    cylinder(d1 = led_shroud_od, d2 = led_shroud_od + 1.60, h = 1.25);
            }
        }

        // Subtract 4x Pre-Drilled PLA+ Pilot Holes
        for (pt = [[4.0, 4.0], [62.0, 4.0], [4.0, 62.0], [62.0, 62.0]]) {
            leadin_h = 0.75;
            cyl_h = pilot_depth - leadin_h - (pilot_bore_d / 2);
            translate([pt[0], pt[1], z_stem_tip - 0.05])
                cylinder(d1 = pilot_leadin_d, d2 = pilot_bore_d, h = leadin_h + 0.05);
            translate([pt[0], pt[1], z_stem_tip + leadin_h])
                cylinder(d = pilot_bore_d, h = cyl_h);
            translate([pt[0], pt[1], z_stem_tip + leadin_h + cyl_h])
                cylinder(d1 = pilot_bore_d, d2 = 0.04, h = pilot_bore_d / 2);
        }

        // Subtract 2x Ø3.20 mm LED Viewing Holes + Lower Dome Flare + Top Bevel
        for (ly = [led_pwr_y, led_byp_y]) {
            translate([led_x, ly, led_shroud_z0 - 0.10])
                cylinder(d = led_hole_d, h = (z_front - led_shroud_z0) + 0.30);
            translate([led_x, ly, led_shroud_z0 - 0.05])
                cylinder(d1 = 4.20, d2 = led_hole_d, h = 1.25);
            translate([led_x, ly, z_front - 0.35])
                cylinder(d1 = led_hole_d, d2 = led_hole_d + 0.70, h = 0.40);
        }

        // Subtract -Y Split U-Slot for J1-J3 Termination Wires
        translate([0, y_ext_min - 0.50, 0])
            rotate([-90, 0, 0])
                linear_extrude(height = (y_int_min - y_ext_min) + 1.20)
                    rrect2d(slot_x_min, slot_x_max, -slot_z_top, -(z_cover_rim - 3.0), slot_top_r);
    }
}

module wall_base_datum() {
    z_seat = z_wall + cbore_depth;
    tx0 = slot_x_min + tongue_gap;
    tx1 = slot_x_max - tongue_gap;

    difference() {
        union() {
            hull() {
                translate([0, 0, z_wall])
                    linear_extrude(height = 0.01)
                        rrect2d(-2.50 + 0.35, 68.50 - 0.35, -2.35 + 0.35, 66.95 - 0.35, 3.80);
                translate([0, 0, z_wall + 0.35])
                    linear_extrude(height = (z_base_floor - z_wall) - 0.35)
                        rrect2d(-2.50, 68.50, -2.35, 66.95, 4.15);
            }
            // Integrated Flush -Y Wire-Dam Closing Tongue
            translate([tx0, 0, 0])
                rotate([90, 0, 90])
                    linear_extrude(height = tx1 - tx0)
                        polygon([
                            [y_ext_min + 0.35, z_wall],
                            [y_ext_min, z_wall + 0.35],
                            [y_ext_min, tongue_z_top - 0.55],
                            [y_ext_min + 0.55, tongue_z_top],
                            [y_int_min - 0.45, tongue_z_top],
                            [y_int_min, tongue_z_top - 0.45],
                            [y_int_min, z_base_floor],
                            [-0.50, z_base_floor],
                            [-0.50, z_wall]
                        ]);
            // 4x Reinforced Corner Standoffs
            for (pt = [[4.0, 4.0], [62.0, 4.0], [4.0, 62.0], [62.0, 62.0]]) {
                translate([pt[0], pt[1], z_base_floor]) cylinder(d = 8.80, h = 1.80);
                translate([pt[0], pt[1], -2.40]) cylinder(d1 = 8.80, d2 = stem_tip_od, h = 1.60);
                translate([pt[0], pt[1], -0.80]) cylinder(d = stem_tip_od, h = 0.80);
            }
        }
        // 4x Sunk-Screw Counterbores + Sequential Bridge + Ø2.65mm Clearance Holes
        for (pt = [[4.0, 4.0], [62.0, 4.0], [4.0, 62.0], [62.0, 62.0]]) {
            translate([pt[0], pt[1], z_wall - 0.05])
                cylinder(d1 = cbore_d + 0.90, d2 = cbore_d, h = 0.50);
            translate([pt[0], pt[1], z_wall])
                cylinder(d = cbore_d, h = cbore_depth);
            translate([pt[0] - cbore_d/2, pt[1] - base_clear_d/2, z_seat])
                cube([cbore_d, base_clear_d, 0.22]);
            translate([pt[0] - base_clear_d/2, pt[1] - base_clear_d/2, z_seat + 0.20])
                cube([base_clear_d, base_clear_d, 0.22]);
            translate([pt[0], pt[1], z_seat])
                cylinder(d = base_clear_d, h = 0.10 - z_seat);
        }
    }
}

if (render_mode == "cover_print") {
    translate([0, 0, -z_cover_rim]) front_cover_datum();
} else if (render_mode == "base_print") {
    translate([0, 0, -z_wall]) wall_base_datum();
} else if (render_mode == "section_led") {
    difference() {
        union() {
            color("SlateGray", 0.85) front_cover_datum();
            color("DarkSeaGreen", 0.95) wall_base_datum();
        }
        translate([led_x, -20, -20]) cube([50, 120, 60]);
    }
} else {
    color("SlateGray", 0.85) front_cover_datum();
    color("DarkSeaGreen", 0.95) wall_base_datum();
}
