# Rebuild the outdoor LoRa node enclosure.
#
#   freecadcmd hardware/freecad/build_enclosure.py
#   xvfb-run -a freecad hardware/freecad/render_views.py
#
# Source dimensions are the drawings in hardware/*.avif.
# Printed parts: FrontBody (dark green), BackCover (yellow-green), BatteryDoor (orange).
# Everything named Ref_* is fit geometry, not a print. Colors are written into the FCStd
# by render_views.py, because freecadcmd has no viewport.

import math
import os

import FreeCAD as App
import Part

try:
    import Mesh
    import MeshPart
except ImportError:
    Mesh = None
    MeshPart = None

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
FREECAD_DIR = os.path.join(ROOT, "hardware", "freecad")
EXPORT_DIR = os.path.join(ROOT, "hardware", "exports")
FCSTD = os.path.join(FREECAD_DIR, "lora_node_enclosure.FCStd")

# Photo dimensions and the few assumed fits (cell, fasteners, print clearance).
P = {
    "wall": 2.8,
    "top_wall": 3.0,
    "bot_wall": 2.8,
    "left_wall": 3.2,
    "back_th": 3.6,
    "front_bat_wall": 2.8,
    "bat_w": 19.6,            # Ø18.6 cell + 0.5 mm clearance per side
    "bat_d": 19.6,            # depth in Y for Ø18.6 cell
    "dovetail_bevel": 1.0,    # 45 deg rail flare per side
    "dovetail_clear": 0.22,   # sliding fit per side
    "div_land": 2.6,          # gasket land for BackCover left edge
    "board_gap": 3.0,
    "corner_r": 2.2,
    # LOLIN32 Lite USB-C (S445e055ea7ce4425979904eba8a26be3W.avif)
    "esp_l": 49.20,
    "esp_w": 25.50,
    "esp_t": 1.6,
    "esp_usb_from_jst": 18.5, # measured from photo: USB-C center from JST-side edge
    "esp_jst_from_jst": 4.4,  # measured from photo: JST center from JST-side edge
    "esp_recess": 5.5,        # ESP32 bottom PCB edge z; recesses USB-C 4.7 mm inside bottom face
    "usb_shell_w": 9.0,       # USB-C metal receptacle width
    "usb_shell_h": 3.3,       # USB-C metal receptacle height
    "usb_boot_w": 12.4,       # recessed outer stadium pocket width for cable boot
    "usb_boot_h": 6.8,        # recessed outer stadium pocket height for cable boot
    # E22-900T30D (S5f9a22bdfe0442b0a0560599289d51b6L.avif)
    "e22_l": 43.0,
    "e22_w": 24.0,
    "e22_pcb_t": 1.6,
    "e22_shield": 2.6,        # drawing 4.20±0.1 is PCB + shield total
    "e22_pin_back": 8.6,      # drawing 12.8±0.1 total minus 4.20 PCB+shield
    "sma_d": 6.20,
    "sma_hole_d": 6.60,       # exact circular clearance hole for Ø6.20 barrel
    "sma_len": 12.5,
    "sma_thread": 11.0,
    "sma_center_from_left": 19.0,  # drawing 19.0 runs from far edge to barrel center
    # 0.96" 4-pin OLED (S69ad8c78d8a64ceda21655681909014f5.avif)
    "oled_w": 24.7,
    "oled_h": 27.0,
    "oled_t": 3.0,
    "oled_skin": 1.6,
    "window_w": 22.2,
    "window_h": 11.2,
    "window_z_shift": 1.5,    # active area center is 1.5 mm toward pin edge (top)
    # 18650 cell and fixed plate spring contacts
    "cell_d": 18.6,
    "cell_l": 65.0,
    "cell_l_max": 70.0,
    "plate_w": 13.0,
    "plate_h": 13.0,
    "plate_t": 0.5,
    # Fasteners (2x M3x10 from back face into heat-sets in FrontBody)
    "boss_r": 4.5,
    "insert_d": 4.0,
    "insert_depth": 5.2,
    "screw_clear_d": 3.4,
    "cbore_d": 6.2,
    "cbore_h": 2.2,
    "screw_len": 10.0,        # M3x10 under the head
    # Perimeter silicone cord seal on BackCover
    "gasket_w": 1.45,
    "gasket_d": 1.10,
}

# Same map is applied in render_views.py, which saves colors into the FCStd.
COLORS = {
    "FrontBody": (0.16, 0.38, 0.26),
    "BackCover": (0.62, 0.74, 0.34),
    "BatteryDoor": (0.88, 0.42, 0.12),
    "Ref_ESP32": (0.15, 0.38, 0.78),
    "Ref_USBC": (0.78, 0.80, 0.84),
    "Ref_JST": (0.93, 0.93, 0.90),
    "Ref_E22": (0.74, 0.16, 0.13),
    "Ref_E22Pins": (0.86, 0.68, 0.26),
    "Ref_ModuleSMA": (0.74, 0.56, 0.18),
    "Ref_Antenna": (0.10, 0.10, 0.11),
    "Ref_OLED": (0.15, 0.74, 0.80),
    "Ref_Cell": (0.18, 0.48, 0.64),
    "Ref_PlateBot": (0.80, 0.82, 0.85),
    "Ref_PlateTop": (0.86, 0.68, 0.26),
    "Ref_Screw_BL": (0.70, 0.72, 0.74),
    "Ref_Screw_TR": (0.70, 0.72, 0.74),
}


def V(x, y, z):
    return App.Vector(float(x), float(y), float(z))


def box(x, y, z, dx, dy, dz):
    return Part.makeBox(float(dx), float(dy), float(dz), V(x, y, z))


def cyl(r, h, x, y, z, dx=0, dy=0, dz=1):
    return Part.makeCylinder(float(r), float(h), V(x, y, z), V(dx, dy, dz))


def fuse_many(shapes):
    out = shapes[0]
    for s in shapes[1:]:
        out = out.fuse(s)
    return out


def stadium_z(cx, cy, w, h, z0, z1):
    """Exact rounded-rectangle (stadium/capsule) in X-Y extruded along Z."""
    r = h / 2.0
    dx = max(0.05, (w - h) / 2.0)
    x_l = cx - dx
    x_r = cx + dx
    p1 = V(x_l, cy - r, z0)
    p2 = V(x_r, cy - r, z0)
    p3 = V(x_r, cy + r, z0)
    p4 = V(x_l, cy + r, z0)
    m_r = V(x_r + r, cy, z0)
    m_l = V(x_l - r, cy, z0)
    edges = [
        Part.LineSegment(p1, p2).toShape(),
        Part.Arc(p2, m_r, p3).toShape(),
        Part.LineSegment(p3, p4).toShape(),
        Part.Arc(p4, m_l, p1).toShape(),
    ]
    wire = Part.Wire(edges)
    face = Part.Face(wire)
    if face.normalAt(0, 0).z < 0:
        face.reverse()
    return face.extrude(V(0, 0, z1 - z0))


def dovetail_z(x0_out, x1_out, y0, y_bev0, y_bev1, y1, bevel, z0, z1):
    """Symmetric 45-degree dovetail profile in X-Y extruded along Z.
    Narrower at outer face y0, flares out by `bevel` per side between y_bev0 and y_bev1."""
    pts = [
        V(x0_out, y0, z0),
        V(x1_out, y0, z0),
        V(x1_out, y_bev0, z0),
        V(x1_out + bevel, y_bev1, z0),
        V(x1_out + bevel, y1, z0),
        V(x0_out - bevel, y1, z0),
        V(x0_out - bevel, y_bev1, z0),
        V(x0_out, y_bev0, z0),
        V(x0_out, y0, z0),
    ]
    face = Part.Face(Part.makePolygon(pts))
    if face.normalAt(0, 0).z < 0:
        face.reverse()
    return face.extrude(V(0, 0, z1 - z0))


def _circles_box(cx, cz, r, x0, z0, x1, z1):
    x = min(max(cx, x0), x1)
    z = min(max(cz, z0), z1)
    return (cx - x) ** 2 + (cz - z) ** 2 < r * r


def layout(p):
    """Every placement used by the solids, derived from P."""
    wall = p["wall"]
    top_wall = p["top_wall"]
    bot_wall = p["bot_wall"]
    back_th = p["back_th"]
    bevel = p["dovetail_bevel"]

    # X layout: [left_wall | battery bay | rail land | BackCover seam | elec bay | right_wall]
    bat_x0 = p["left_wall"]
    bat_x1 = bat_x0 + p["bat_w"]
    cell_cx = (bat_x0 + bat_x1) / 2.0
    # Right side of FrontBody's dovetail rail ends at back_x0; BackCover covers back_x0..width.
    back_x0 = bat_x1 + bevel + 1.0
    elec_x0 = back_x0 + p["div_land"]
    e22_x0 = elec_x0 + 1.0
    e22_x1 = e22_x0 + p["e22_w"]
    sma_x = e22_x0 + p["sma_center_from_left"]
    esp_x0 = e22_x1 + p["board_gap"]
    esp_x1 = esp_x0 + p["esp_w"]
    elec_x1 = esp_x1 + 1.5
    width = elec_x1 + wall

    # Y layout: Y=0 is BACK outer face, Y=depth is FRONT display face.
    bat_y0 = back_th
    bat_y1 = bat_y0 + p["bat_d"]
    depth = bat_y1 + p["front_bat_wall"]
    cell_cy = (bat_y0 + bat_y1) / 2.0

    # E22 sits shield-toward-FRONT (+Y), pins-toward-BACK (-Y), so SMA is 19.0 mm from e22_x0.
    e22_pin_y0 = back_th + 0.8
    e22_pcb_y0 = e22_pin_y0 + p["e22_pin_back"]
    e22_pcb_y1 = e22_pcb_y0 + p["e22_pcb_t"]
    e22_shield_y1 = e22_pcb_y1 + p["e22_shield"]
    sma_y = (e22_pcb_y0 + e22_pcb_y1) / 2.0

    # ESP32 sits components-toward-FRONT (+Y).
    esp_pcb_y0 = 11.4
    esp_pcb_y1 = esp_pcb_y0 + p["esp_t"]
    usb_cx = esp_x0 + p["esp_usb_from_jst"]
    jst_cx = esp_x0 + p["esp_jst_from_jst"]
    usb_cy = esp_pcb_y1 + p["usb_shell_h"] / 2.0

    # OLED in FrontBody front bezel, upper center right below the antenna.
    oled_y1 = depth - p["oled_skin"]
    oled_y0 = oled_y1 - p["oled_t"]

    # Z layout: driven by 70 mm protected 18650 + fixed top/bottom plate contacts.
    # Bottom flat positive plate sits z = 3.5..4.0 (dimple to 4.5); cell starts z = 4.6.
    # 70 mm protected cell reaches z = 74.6; top leaf-spring plate base sits z = 75.8..76.3.
    bot_plate_z = bot_wall + 0.7
    cell_z0 = bot_plate_z + p["plate_t"] + 0.6   # +0.5 dimple + 0.1 gap
    cell_z1 = cell_z0 + p["cell_l"]              # nominal 65 mm cell top
    top_plate_z = cell_z0 + p["cell_l_max"] + 1.2
    bat_z1 = top_plate_z + p["plate_t"] + 0.7
    height = bat_z1 + top_wall
    elec_z0 = bot_wall
    elec_z1 = height - top_wall

    e22_z1 = elec_z1 - 0.3
    e22_z0 = e22_z1 - p["e22_l"]
    exposed_sma = e22_z1 + p["sma_len"] - height

    esp_z0 = p["esp_recess"]
    esp_z1 = esp_z0 + p["esp_l"]
    usb_mouth_z = esp_z0 - 0.8

    # OLED directly under the SMA antenna, near the top of the front face.
    oled_cx = sma_x
    oled_cz = elec_z1 - 1.4 - p["oled_h"] / 2.0
    win_cz = oled_cz + p["window_z_shift"]

    # Two M3 screws on the back cover, opposite corners of the electronics bay.
    bosses = [
        ("BL", elec_x0 + 7.2, elec_z0 + 7.5),
        ("TR", elec_x1 - 7.0, elec_z1 - 7.5),
    ]

    L = dict(p)
    L.update(
        {
            "bat_x0": bat_x0,
            "bat_x1": bat_x1,
            "bat_y0": bat_y0,
            "bat_y1": bat_y1,
            "bat_z1": bat_z1,
            "cell_cx": cell_cx,
            "cell_cy": cell_cy,
            "back_x0": back_x0,
            "elec_x0": elec_x0,
            "elec_x1": elec_x1,
            "elec_z0": elec_z0,
            "elec_z1": elec_z1,
            "width": width,
            "depth": depth,
            "height": height,
            "e22_x0": e22_x0,
            "e22_x1": e22_x1,
            "e22_z0": e22_z0,
            "e22_z1": e22_z1,
            "e22_pin_y0": e22_pin_y0,
            "e22_pcb_y0": e22_pcb_y0,
            "e22_pcb_y1": e22_pcb_y1,
            "e22_shield_y1": e22_shield_y1,
            "sma_x": sma_x,
            "sma_y": sma_y,
            "exposed_sma": exposed_sma,
            "esp_x0": esp_x0,
            "esp_x1": esp_x1,
            "esp_z0": esp_z0,
            "esp_z1": esp_z1,
            "esp_pcb_y0": esp_pcb_y0,
            "esp_pcb_y1": esp_pcb_y1,
            "usb_cx": usb_cx,
            "usb_cy": usb_cy,
            "usb_mouth_z": usb_mouth_z,
            "jst_cx": jst_cx,
            "oled_cx": oled_cx,
            "oled_cz": oled_cz,
            "win_cz": win_cz,
            "oled_y0": oled_y0,
            "oled_y1": oled_y1,
            "bot_plate_z": bot_plate_z,
            "top_plate_z": top_plate_z,
            "cell_z0": cell_z0,
            "cell_z1": cell_z1,
            "bosses": bosses,
        }
    )
    return L


def assert_fit(L):
    problems = []
    if len(L["bosses"]) > 4:
        problems.append("more than 4 screws")
    if L["esp_x0"] < L["e22_x1"] + 2.5:
        problems.append("E22 and ESP32 too close in X")
    if L["oled_y0"] < L["e22_shield_y1"] + 2.0:
        problems.append("OLED hits E22 shield in Y")
    if L["e22_pin_y0"] < L["back_th"] + 0.5:
        problems.append("E22 pin tails hit BackCover")
    if L["bat_x0"] - L["dovetail_bevel"] < 1.8:
        problems.append("left dovetail breaks outer left wall")
    if L["exposed_sma"] < 8.0:
        problems.append("module SMA only sticks out %.1f mm" % L["exposed_sma"])
    if L["sma_y"] - L["sma_hole_d"] / 2.0 < L["back_th"] + 2.0:
        problems.append("SMA hole too close to BackCover")
    if L["sma_y"] + L["sma_hole_d"] / 2.0 > L["depth"] - 2.0:
        problems.append("SMA hole too close to front face")
    if L["usb_cx"] + L["usb_boot_w"] / 2.0 > L["elec_x1"] - 0.8:
        problems.append("USB-C boot pocket hits right wall")
    if L["esp_z1"] > L["elec_z1"] - 12.0:
        problems.append("ESP32 antenna too close to top wall")
    if L["top_plate_z"] - L["cell_z0"] < L["cell_l_max"] + 1.0:
        problems.append("protected 70 mm 18650 does not fit between plates")
    for name, x, z in L["bosses"]:
        r = L["boss_r"] + 1.0
        if _circles_box(x, z, r, L["e22_x0"], L["e22_z0"], L["e22_x1"], L["e22_z1"]):
            problems.append("boss %s hits E22" % name)
        if _circles_box(x, z, r, L["esp_x0"], L["esp_z0"], L["esp_x1"], L["esp_z1"]):
            problems.append("boss %s hits ESP32" % name)
        if _circles_box(
            x,
            z,
            r,
            L["oled_cx"] - L["oled_w"] / 2.0,
            L["oled_cz"] - L["oled_h"] / 2.0,
            L["oled_cx"] + L["oled_w"] / 2.0,
            L["oled_cz"] + L["oled_h"] / 2.0,
        ):
            problems.append("boss %s hits OLED" % name)
    if problems:
        raise RuntimeError("Fit check failed:\n- " + "\n- ".join(problems))


def _pcb_rails(L):
    """Edge rails growing off FrontBody's front wall so PCBs slide in from the back."""
    rails = []

    def rail(x, dx, z, dz, pcb_y0, pcb_y1, open_side, margin=1.2):
        # Solid pillar from front wall (depth) down to pcb_y0 - 0.8, slotted for the PCB.
        # open_side: +1 means PCB is to +X of x, -1 means PCB is to -X of x+dx.
        y_top = L["depth"] - 0.5
        y_bot = pcb_y0 - 0.9
        body = box(x, y_bot, z, dx, y_top - y_bot, dz)
        slot_y0 = pcb_y0 - 0.25
        slot_dy = (pcb_y1 - pcb_y0) + 0.50
        if open_side > 0:
            slot = box(x + dx - margin, slot_y0, z - 0.2, margin + 0.3, slot_dy, dz + 0.4)
        else:
            slot = box(x - 0.3, slot_y0, z - 0.2, margin + 0.3, slot_dy, dz + 0.4)
        return body.cut(slot)

    # E22 rails: keep overlap <= 0.65 mm so they grip the bare PCB margin and stay clear of the RF shield.
    for z in (L["e22_z0"] + 5.0, L["e22_z1"] - 14.0):
        rails.append(rail(L["elec_x0"] - 0.2, 1.85, z, 8.0, L["e22_pcb_y0"], L["e22_pcb_y1"], +1, margin=0.85))
    # E22 right edge below OLED (z < 48):
    rails.append(rail(L["e22_x1"] - 0.65, 1.9, L["e22_z0"] + 5.0, 8.0, L["e22_pcb_y0"], L["e22_pcb_y1"], -1, margin=0.85))

    # ESP32 left edge (below OLED z < 47):
    for z in (L["esp_z0"] + 8.0, L["esp_z0"] + 31.0):
        rails.append(rail(L["esp_x0"] - 1.2, 2.3, z, 8.0, L["esp_pcb_y0"], L["esp_pcb_y1"], +1, margin=1.3))
    # ESP32 right edge (against right wall, clear of OLED):
    for z in (L["esp_z0"] + 8.0, L["esp_z1"] - 12.0):
        rails.append(rail(L["esp_x1"] - 1.1, 2.5, z, 8.0, L["esp_pcb_y0"], L["esp_pcb_y1"], -1, margin=1.3))

    return rails


def make_front_body(L):
    """Monolithic front housing: OLED bezel, electronics cavity, exact ports, and 18650 cradle with dovetail rails."""
    body = box(0, 0, 0, L["width"], L["depth"], L["height"])
    body, _ = fillet_outer_corners(body, L["corner_r"], L["width"], L["height"])

    # Step back the right half (x >= back_x0) by back_th so BackCover sits flush at Y=0.
    back_recess = box(L["back_x0"], -0.5, -0.5, L["width"] - L["back_x0"] + 1.0, L["back_th"] + 0.5, L["height"] + 1.0)
    shape = body.cut(back_recess)

    # Electronics cavity, open toward BackCover (-Y).
    elec_cav = box(
        L["elec_x0"],
        L["back_th"] - 0.5,
        L["elec_z0"],
        L["elec_x1"] - L["elec_x0"],
        L["depth"] - L["back_th"] - L["wall"] + 0.5,
        L["elec_z1"] - L["elec_z0"],
    )
    shape = shape.cut(elec_cav)

    # 18650 battery bay, open toward the back (-Y) through the dovetail door opening.
    bat_cav = box(
        L["bat_x0"],
        L["back_th"] - 0.2,
        L["bot_wall"],
        L["bat_w"],
        L["bat_d"] + 0.2,
        L["bat_z1"] - L["bot_wall"],
    )
    shape = shape.cut(bat_cav)

    # 45-deg dovetail sliding channel for BatteryDoor: open at z=0, stopped by top_wall at z=bat_z1.
    # Straight outer lip Y=0..1.2, 45-deg flare Y=1.2..2.2, straight inner land Y=2.2..3.6.
    dt_channel = dovetail_z(
        L["bat_x0"],
        L["bat_x1"],
        -0.5,
        1.2,
        1.2 + L["dovetail_bevel"],
        L["back_th"] + 0.2,
        L["dovetail_bevel"],
        -0.5,
        L["bat_z1"],
    )
    shape = shape.cut(dt_channel)

    # Small detent catch pocket on the back of FrontBody's bottom wall for BatteryDoor's snap latch.
    detent = box(L["cell_cx"] - 3.6, L["back_th"] - 0.2, 1.0, 7.2, 1.0, 1.8)
    shape = shape.cut(detent)

    # Contact plate retention slots & wire slots into the electronics bay.
    # Each slot is a shallow U-groove at z = bot_plate_z and top_plate_z + small wire slit in divider.
    pw = L["plate_w"] + 0.6
    px0 = L["cell_cx"] - pw / 2.0
    for pz in (L["bot_plate_z"] - 0.15, L["top_plate_z"] - 0.15):
        # Side retention pockets slightly wider than bat_w? No, stay inside walls; use plate stop lips.
        # Wire pass-through slot in the divider wall from battery bay into electronics cavity.
        wire_slot = box(L["bat_x1"] - 0.5, L["cell_cy"] - 2.6, pz - 0.2, L["elec_x0"] - L["bat_x1"] + 1.0, 5.2, 1.6)
        shape = shape.cut(wire_slot)

    # Small retaining ribs inside the battery bay ends so the two metal plates stay seated vertically
    # without interfering with the cell (cell r=9.3, corner clearance is in front/back corners).
    for pz_rib in (L["bot_plate_z"] + L["plate_t"] + 0.15, L["top_plate_z"] - 0.95):
        for sx in (L["bat_x0"] - 0.2, L["bat_x1"] - 1.6):
            # Only in the front corners (y near bat_y1) where the round cell doesn't reach.
            rib = box(sx, L["bat_y1"] - 2.6, pz_rib, 1.8, 2.8, 0.8)
            shape = shape.fuse(rib)

    # Internal USB-C shroud block at bottom of electronics bay (z = 0 .. esp_z0) to deeply enclose the port.
    shroud_w = L["usb_boot_w"] + 4.4
    shroud_y0 = L["usb_cy"] - L["usb_boot_h"] / 2.0 - 2.0
    shroud_y1 = L["depth"] - 0.5
    usb_shroud = box(
        L["usb_cx"] - shroud_w / 2.0,
        shroud_y0,
        L["bot_wall"] - 0.3,
        shroud_w,
        shroud_y1 - shroud_y0,
        L["esp_z0"] - L["bot_wall"] + 0.3,
    )
    shape = shape.fuse(usb_shroud)

    # Cut EXACT stadium recessed pocket for USB-C cable boot (z = -0.5 .. usb_mouth_z - 0.2)
    # and EXACT tighter stadium frame around the metal USB-C shell (z = usb_mouth_z - 0.3 .. esp_z0 + 0.5).
    boot_cut = stadium_z(
        L["usb_cx"],
        L["usb_cy"],
        L["usb_boot_w"],
        L["usb_boot_h"],
        -0.5,
        L["usb_mouth_z"] - 0.15,
    )
    shell_cut = stadium_z(
        L["usb_cx"],
        L["usb_cy"],
        L["usb_shell_w"] + 0.6,
        L["usb_shell_h"] + 0.6,
        L["usb_mouth_z"] - 0.4,
        L["esp_z0"] + 0.6,
    )
    shape = shape.cut(boot_cut).cut(shell_cut)

    # Cut EXACT circular hole for the E22 module's own SMA barrel through the top wall.
    sma_hole = cyl(L["sma_hole_d"] / 2.0, L["top_wall"] + 1.4, L["sma_x"], L["sma_y"], L["elec_z1"] - 0.7)
    shape = shape.cut(sma_hole)

    # OLED pocket and bezel window in the upper center of the front wall (+Y).
    # First build a local bezel frame around the OLED PCB, growing from the front wall.
    ox = L["oled_cx"] - (L["oled_w"] + 0.6) / 2.0
    oz = L["oled_cz"] - (L["oled_h"] + 0.6) / 2.0
    ow = L["oled_w"] + 0.6
    oh = L["oled_h"] + 0.6
    wall_t = 1.6
    bezel_outer = box(
        ox - wall_t,
        L["oled_y0"] - 0.8,
        oz - wall_t,
        ow + 2 * wall_t,
        L["depth"] - L["oled_y0"] + 0.6,
        oh + 2 * wall_t,
    )
    # Trim bezel_outer so it stays inside the electronics cavity in X and Z.
    bezel_clip = box(
        L["elec_x0"] - 0.2,
        L["oled_y0"] - 1.0,
        L["elec_z0"] - 0.2,
        L["elec_x1"] - L["elec_x0"] + 0.4,
        L["depth"] - L["oled_y0"] + 1.2,
        L["elec_z1"] - L["elec_z0"] + 0.4,
    )
    shape = shape.fuse(bezel_outer.common(bezel_clip))

    # Cut OLED PCB pocket open toward -Y, stopped by the 1.6 mm front skin.
    oled_pocket = box(ox, L["oled_y0"] - 1.2, oz, ow, L["oled_y1"] - (L["oled_y0"] - 1.2), oh)
    # Wire exit notch on the top wall of the OLED bezel for the 4 I2C pins.
    oled_wire_notch = box(L["oled_cx"] - 5.5, L["oled_y0"] - 1.2, oz + oh - 0.2, 11.0, 3.6, wall_t + 0.6)
    # Display window through the front bezel skin, aligned to the active area.
    win = box(
        L["oled_cx"] - L["window_w"] / 2.0,
        L["oled_y1"] - 0.3,
        L["win_cz"] - L["window_h"] / 2.0,
        L["window_w"],
        L["oled_skin"] + 0.8,
        L["window_h"],
    )
    shape = shape.cut(oled_pocket).cut(oled_wire_notch).cut(win)

    # Small snap lips on the left/right edges of the OLED bezel to retain the display.
    for lx in (ox, ox + ow - 1.0):
        lip = box(lx, L["oled_y0"] - 0.75, oz + 7.0, 1.0, 0.70, oh - 14.0)
        shape = shape.fuse(lip)

    # PCB mounting rails growing off the front wall.
    for r in _pcb_rails(L):
        shape = shape.fuse(r)

    # Two M3 heat-set bosses growing from the front wall to Y = back_th.
    boss_y0 = L["back_th"]
    boss_h = L["depth"] - boss_y0 - 0.5
    into = L["screw_len"] - (L["back_th"] - L["cbore_h"])
    pilot_depth = max(L["insert_depth"], into + 1.0)
    for _name, bx, bz in L["bosses"]:
        shape = shape.fuse(cyl(L["boss_r"], boss_h, bx, boss_y0, bz, 0, 1, 0))
        shape = shape.cut(cyl(L["insert_d"] / 2.0, pilot_depth + 0.4, bx, boss_y0 - 0.4, bz, 0, 1, 0))

    return shape.removeSplitter()


def make_back_cover(L):
    """Removable back cover over the electronics bay: 2 back M3 screws, perimeter silicone gasket, hold-down ribs."""
    x0 = L["back_x0"] + 0.15
    w = L["width"] - x0
    # Match the outer right-corner fillets of FrontBody.
    full = box(0, 0, 0, L["width"], L["back_th"], L["height"])
    full, _ = fillet_outer_corners(full, L["corner_r"], L["width"], L["height"])
    body = full.common(box(x0, -0.1, -0.1, w + 0.2, L["back_th"] + 0.2, L["height"] + 0.2))

    # Inner locating lip stepping 1.2 mm into the electronics cavity, clear of the USB shroud.
    clr = 0.25
    lip_t = 0.95
    lip_h = 1.20
    lx0 = L["elec_x0"] + clr
    lx1 = L["elec_x1"] - clr
    lz0 = L["elec_z0"] + clr
    lz1 = L["elec_z1"] - clr
    outer = box(lx0, L["back_th"] - 0.05, lz0, lx1 - lx0, lip_h + 0.05, lz1 - lz0)
    inner = box(
        lx0 + lip_t,
        L["back_th"] - 0.2,
        lz0 + lip_t,
        (lx1 - lx0) - 2 * lip_t,
        lip_h + 0.5,
        (lz1 - lz0) - 2 * lip_t,
    )
    lip = outer.cut(inner)
    # Notch bottom lip around the USB-C shroud so it doesn't interfere.
    shroud_notch = box(L["usb_cx"] - L["usb_boot_w"] / 2.0 - 2.6, L["back_th"] - 0.2, lz0 - 0.5, L["usb_boot_w"] + 5.2, lip_h + 0.6, 3.6)
    shape = body.fuse(lip.cut(shroud_notch))

    # Gentle PCB hold-down posts from BackCover to back of E22 and ESP32 (clear of E22 pins).
    # E22 back face is at e22_pcb_y0 (13.0); keep 0.2 mm clearance so overlap is 0.0.
    e22_post_h = L["e22_pcb_y0"] - L["back_th"] - 0.25
    for pz in (L["e22_z0"] + 16.0, L["e22_z1"] - 8.0):
        shape = shape.fuse(cyl(2.0, e22_post_h, L["e22_x0"] + 6.0, L["back_th"] - 0.1, pz, 0, 1, 0))
    esp_post_h = L["esp_pcb_y0"] - L["back_th"] - 0.25
    for pz in (L["esp_z0"] + 16.0, L["esp_z1"] - 10.0):
        shape = shape.fuse(cyl(2.0, esp_post_h, L["esp_x0"] + L["esp_w"] / 2.0, L["back_th"] - 0.1, pz, 0, 1, 0))

    # Silicone cord gasket groove on the inner mating face (Y = back_th), centered on the 2.6..3.0 mm perimeter land.
    gw = L["gasket_w"]
    gd = L["gasket_d"]
    gy = L["back_th"] - gd
    gx0 = (L["back_x0"] + L["elec_x0"]) / 2.0 - gw / 2.0
    gx1 = (L["elec_x1"] + L["width"]) / 2.0 - gw / 2.0
    gz0 = L["bot_wall"] / 2.0 - gw / 2.0
    gz1 = L["height"] - L["top_wall"] / 2.0 - gw / 2.0
    grooves = [
        box(gx0, gy, gz0, (gx1 + gw) - gx0, gd + 0.1, gw),
        box(gx0, gy, gz1, (gx1 + gw) - gx0, gd + 0.1, gw),
        box(gx0, gy, gz0, gw, gd + 0.1, (gz1 + gw) - gz0),
        box(gx1, gy, gz0, gw, gd + 0.1, (gz1 + gw) - gz0),
    ]
    for g in grooves:
        shape = shape.cut(g)

    # Two counterbored M3 screw holes entering from the BACK face (Y=0).
    for _name, bx, bz in L["bosses"]:
        shape = shape.cut(cyl(L["screw_clear_d"] / 2.0, L["back_th"] + 1.0, bx, -0.5, bz, 0, 1, 0))
        shape = shape.cut(cyl(L["cbore_d"] / 2.0, L["cbore_h"] + 0.3, bx, -0.3, bz, 0, 1, 0))

    return shape.removeSplitter()


def make_battery_door(L):
    """Tool-less toy-style sliding battery door on the back face with 45-deg dovetail rails and snap detent."""
    c = L["dovetail_clear"]
    y_in = L["back_th"] - 0.25
    z_top = L["bat_z1"] - 0.25
    door = dovetail_z(
        L["bat_x0"] + c,
        L["bat_x1"] - c,
        0.0,
        1.2,
        1.2 + L["dovetail_bevel"],
        y_in,
        L["dovetail_bevel"],
        0.2,
        z_top,
    )

    # Two relief slots flanking a central flexible snap-latch tab at the bottom end.
    tab_half = 3.2
    slot_w = 1.0
    for sx in (L["cell_cx"] - tab_half - slot_w, L["cell_cx"] + tab_half):
        door = door.cut(box(sx, -0.2, 0.0, slot_w, y_in + 0.4, 11.5))

    # Small snap detent nub on the inner face of the latch tab; clicks into FrontBody's bottom wall pocket.
    nub = box(L["cell_cx"] - 3.0, y_in - 0.1, 1.3, 6.0, 0.85, 1.3)
    door = door.fuse(nub)

    # Thumb-grip ridges on the outer face (Y=0) near the bottom so it slides smoothly with one thumb.
    for gz in (15.0, 18.0, 21.0, 24.0):
        door = door.cut(box(L["cell_cx"] - 6.0, -0.1, gz, 12.0, 0.55, 1.2))

    return door.removeSplitter()


def _make_plate_bot(L):
    """Fixed flat positive contact plate with central dimple and solder tab into the electronics bay."""
    pw, ph, pt = L["plate_w"], L["plate_h"], L["plate_t"]
    plate = box(L["cell_cx"] - pw / 2.0, L["cell_cy"] - ph / 2.0, L["bot_plate_z"], pw, ph, pt)
    dimple = cyl(2.6, 0.5, L["cell_cx"], L["cell_cy"], L["bot_plate_z"] + pt)
    tab = box(L["cell_cx"] + pw / 2.0 - 0.5, L["cell_cy"] - 1.8, L["bot_plate_z"], L["elec_x0"] + 1.4 - (L["cell_cx"] + pw / 2.0 - 0.5), 3.6, pt)
    return plate.fuse(dimple).fuse(tab)


def _make_plate_top(L):
    """Fixed negative leaf-spring contact plate: flat base in top slot + folded V-spring tongue pressing the cell."""
    pw, ph, pt = L["plate_w"], L["plate_h"], L["plate_t"]
    z_base = L["top_plate_z"]
    base = box(L["cell_cx"] - pw / 2.0, L["cell_cy"] - ph / 2.0, z_base, pw, ph, pt)
    tab = box(L["cell_cx"] + pw / 2.0 - 0.5, L["cell_cy"] - 1.8, z_base, L["elec_x0"] + 1.4 - (L["cell_cx"] + pw / 2.0 - 0.5), 3.6, pt)
    # Angled leaf-spring tongue reaching down to touch a nominal 65 mm cell (cell_z1 + 0.1).
    z_tip = L["cell_z1"] + 0.15
    y_c = L["cell_cy"]
    # Leaf polygon in X-Z extruded across 6 mm in Y.
    x0 = L["cell_cx"] - 4.5
    x1 = L["cell_cx"] + 4.5
    pts = [
        V(x0, y_c - 3.0, z_base + 0.05),
        V(x0 + 1.2, y_c - 3.0, z_base + 0.05),
        V(L["cell_cx"] + 2.5, y_c - 3.0, z_tip + 0.5),
        V(L["cell_cx"] + 2.5, y_c - 3.0, z_tip),
        V(L["cell_cx"] - 2.0, y_c - 3.0, z_tip),
        V(x0, y_c - 3.0, z_base - 0.5),
        V(x0, y_c - 3.0, z_base + 0.05),
    ]
    face = Part.Face(Part.makePolygon(pts))
    if face.normalAt(0, 0).y < 0:
        face.reverse()
    leaf = face.extrude(V(0, 6.0, 0))
    return base.fuse(tab).fuse(leaf)


def make_references(L):
    refs = []

    # LOLIN32 Lite USB-C
    refs.append(("Ref_ESP32", box(L["esp_x0"], L["esp_pcb_y0"], L["esp_z0"], L["esp_w"], L["esp_t"], L["esp_l"])))
    refs.append(
        (
            "Ref_USBC",
            stadium_z(
                L["usb_cx"],
                L["usb_cy"],
                L["usb_shell_w"],
                L["usb_shell_h"],
                L["usb_mouth_z"],
                L["esp_z0"] + 6.5,
            ),
        )
    )
    refs.append(("Ref_JST", box(L["jst_cx"] - 3.8, L["esp_pcb_y1"], L["esp_z0"] + 0.2, 7.6, 5.6, 6.2)))

    # E22-900T30D (shield toward +Y, pins toward -Y)
    e22_pcb = box(L["e22_x0"], L["e22_pcb_y0"], L["e22_z0"], L["e22_w"], L["e22_pcb_t"], L["e22_l"])
    e22_shield = box(
        L["e22_x0"] + 0.8,
        L["e22_pcb_y1"],
        L["e22_z0"] + 5.0,
        L["e22_w"] - 1.6,
        L["e22_shield"],
        L["e22_l"] - 10.0,
    )
    refs.append(("Ref_E22", e22_pcb.fuse(e22_shield)))
    refs.append(
        (
            "Ref_E22Pins",
            box(L["e22_x0"] + 3.6, L["e22_pin_y0"], L["e22_z0"] + 0.8, 16.8, L["e22_pin_back"], 1.8),
        )
    )
    refs.append(("Ref_ModuleSMA", cyl(L["sma_d"] / 2.0, L["sma_len"], L["sma_x"], L["sma_y"], L["e22_z1"])))
    refs.append(("Ref_Antenna", cyl(3.4, 80.0, L["sma_x"], L["sma_y"], L["e22_z1"] + L["sma_len"])))

    # 0.96" OLED in FrontBody upper center
    refs.append(
        (
            "Ref_OLED",
            box(
                L["oled_cx"] - L["oled_w"] / 2.0,
                L["oled_y0"],
                L["oled_cz"] - L["oled_h"] / 2.0,
                L["oled_w"],
                L["oled_t"],
                L["oled_h"],
            ),
        )
    )

    # 18650 cell and two fixed metal contact plates
    refs.append(("Ref_Cell", cyl(L["cell_d"] / 2.0, L["cell_l"], L["cell_cx"], L["cell_cy"], L["cell_z0"])))
    refs.append(("Ref_PlateBot", _make_plate_bot(L)))
    refs.append(("Ref_PlateTop", _make_plate_top(L)))

    # Two M3x10 socket head screws entering from Y=0 (BACK face)
    head_h = 2.0
    for name, bx, bz in L["bosses"]:
        head = cyl(2.75, head_h, bx, 0.1, bz, 0, 1, 0)
        shank = cyl(1.45, L["screw_len"], bx, 0.1 + head_h, bz, 0, 1, 0)
        refs.append(("Ref_Screw_" + name, head.fuse(shank)))

    return refs


def common_volume(a, b):
    common = a.common(b)
    if common.isNull():
        return 0.0
    return float(common.Volume)


def fillet_outer_corners(shape, radius, width, height):
    """Fillet the 4 outer edges running along Y (front-to-back corners)."""
    edges = []
    for e in shape.Edges:
        if len(e.Vertexes) < 2:
            continue
        d = e.Vertexes[-1].Point - e.Vertexes[0].Point
        if d.Length < 2.0:
            continue
        direction = App.Vector(d)
        direction.normalize()
        if abs(direction.dot(V(0, 1, 0))) < 0.98:
            continue
        mid = e.CenterOfMass
        on_x = mid.x < 1.0 or mid.x > width - 1.0
        on_z = mid.z < 1.0 or mid.z > height - 1.0
        if on_x and on_z:
            edges.append(e)
    if not edges:
        return shape, "skipped fillet, no outer Y edges found"
    try:
        filleted = shape.makeFillet(radius, edges)
        if filleted.isValid() and filleted.Volume > 0:
            return filleted, "filleted %d edges r=%.1f" % (len(edges), radius)
    except Exception as exc:
        return shape, "fillet failed: %s" % exc
    return shape, "fillet produced an invalid solid"


def add_feature(doc, name, shape, group):
    obj = doc.addObject("Part::Feature", name)
    obj.Shape = shape
    group.addObject(obj)
    return obj


def write_spreadsheet(doc, L):
    sheet = doc.addObject("Spreadsheet::Sheet", "Params")
    sheet.set("A1", "parameter")
    sheet.set("B1", "value_mm")
    sheet.set("C1", "note")
    notes = {
        "width": "outer width X",
        "depth": "outer depth Y (back to front)",
        "height": "outer height Z",
        "esp_l": "photo: LOLIN32 Lite USB-C length",
        "esp_w": "photo: LOLIN32 Lite USB-C width",
        "esp_usb_from_jst": "photo: USB-C center from JST-side edge",
        "esp_recess": "ESP32 bottom edge Z; recesses USB-C inside wall",
        "e22_l": "photo: E22 PCB length",
        "e22_w": "photo: E22 PCB width",
        "sma_d": "photo: SMA barrel diameter",
        "sma_hole_d": "exact circular hole for SMA barrel",
        "sma_len": "photo: SMA protrusion past PCB edge",
        "sma_center_from_left": "photo: 19.0 from far edge to barrel center",
        "exposed_sma": "barrel standing past outer top face",
        "oled_w": "photo: OLED PCB width",
        "oled_h": "photo: OLED PCB height",
        "window_w": "bezel window width",
        "window_h": "bezel window height",
        "cell_d": "18650 diameter",
        "cell_l_max": "protected 18650 accepted between plates",
    }
    row = 2
    keys = [
        "width",
        "depth",
        "height",
        "wall",
        "back_th",
        "esp_l",
        "esp_w",
        "esp_usb_from_jst",
        "esp_recess",
        "usb_cx",
        "usb_cy",
        "usb_boot_w",
        "usb_boot_h",
        "e22_l",
        "e22_w",
        "e22_pcb_t",
        "e22_shield",
        "e22_pin_back",
        "sma_d",
        "sma_hole_d",
        "sma_len",
        "sma_center_from_left",
        "sma_x",
        "sma_y",
        "exposed_sma",
        "oled_w",
        "oled_h",
        "oled_cx",
        "oled_cz",
        "win_cz",
        "window_w",
        "window_h",
        "cell_d",
        "cell_l",
        "cell_l_max",
        "cell_cx",
        "cell_cy",
        "cell_z0",
        "bot_plate_z",
        "top_plate_z",
        "screw_len",
        "insert_d",
        "gasket_w",
    ]
    for key in keys:
        sheet.set("A%d" % row, key)
        sheet.set("B%d" % row, repr(round(float(L[key]), 3)))
        if key in notes:
            sheet.set("C%d" % row, notes[key])
        row += 1
    sheet.set("A%d" % row, "screw_positions")
    sheet.set("C%d" % row, ", ".join("%s:(%.1f,%.1f)" % (n, x, z) for n, x, z in L["bosses"]))
    return sheet


def export_all(doc):
    os.makedirs(EXPORT_DIR, exist_ok=True)
    front = doc.getObject("FrontBody")
    back = doc.getObject("BackCover")
    door = doc.getObject("BatteryDoor")
    step_print = os.path.join(EXPORT_DIR, "lora_node_printable.step")
    step_all = os.path.join(EXPORT_DIR, "lora_node_assembly.step")
    Part.export([front, back, door], step_print)
    Part.export([o for o in doc.Objects if o.TypeId == "Part::Feature"], step_all)
    if MeshPart is None:
        print("STEP written, MeshPart missing so STL was skipped")
        return
    # Remove stale legacy STL names if present.
    for old in ("base.stl", "lid.stl", "battery_cap.stl"):
        p = os.path.join(EXPORT_DIR, old)
        if os.path.exists(p):
            os.remove(p)
    for obj, fname in ((front, "front_body.stl"), (back, "back_cover.stl"), (door, "battery_door.stl")):
        mesh = MeshPart.meshFromShape(Shape=obj.Shape, LinearDeflection=0.06, AngularDeflection=0.18)
        mesh.write(os.path.join(EXPORT_DIR, fname))
        print("STL", fname, "facets", mesh.CountFacets)


def report(L, front, back, door, refs):
    lines = []
    lines.append("outer %.1f x %.1f x %.1f mm (X Y Z)" % (L["width"], L["depth"], L["height"]))
    lines.append("battery bay X %.1f..%.1f  Y %.1f..%.1f  Z %.1f..%.1f  cell cx=%.1f cy=%.1f" % (
        L["bat_x0"], L["bat_x1"], L["bat_y0"], L["bat_y1"], L["bot_wall"], L["bat_z1"], L["cell_cx"], L["cell_cy"]
    ))
    lines.append("E22 x %.1f..%.1f  z %.1f..%.1f  SMA (%.1f, %.1f) exposed %.1f mm" % (
        L["e22_x0"], L["e22_x1"], L["e22_z0"], L["e22_z1"], L["sma_x"], L["sma_y"], L["exposed_sma"]
    ))
    lines.append("ESP x %.1f..%.1f  z %.1f..%.1f  USB (%.1f, %.1f) mouth z=%.1f" % (
        L["esp_x0"], L["esp_x1"], L["esp_z0"], L["esp_z1"], L["usb_cx"], L["usb_cy"], L["usb_mouth_z"]
    ))
    lines.append("OLED center (%.1f, %.1f) window center (%.1f, %.1f) size %.1f x %.1f" % (
        L["oled_cx"], L["oled_cz"], L["oled_cx"], L["win_cz"], L["window_w"], L["window_h"]
    ))
    lines.append("plates z bot %.1f top %.1f  cell %.1f..%.1f (70mm to %.1f)  screws %d (back)" % (
        L["bot_plate_z"], L["top_plate_z"], L["cell_z0"], L["cell_z1"], L["cell_z0"] + L["cell_l_max"], len(L["bosses"])
    ))
    lines.append("volumes mm3  front %.0f  back %.0f  door %.0f" % (front.Volume, back.Volume, door.Volume))
    fb = common_volume(front, back)
    fd = common_volume(front, door)
    bd = common_volume(back, door)
    lines.append("overlap front/back %.1f   front/door %.1f   back/door %.1f" % (fb, fd, bd))
    if fb > 5.0 or fd > 5.0 or bd > 5.0:
        lines.append("  ** SHELL INTERFERENCE")

    watch = {
        "Ref_ESP32",
        "Ref_USBC",
        "Ref_JST",
        "Ref_E22",
        "Ref_E22Pins",
        "Ref_ModuleSMA",
        "Ref_Antenna",
        "Ref_OLED",
        "Ref_Cell",
        "Ref_PlateBot",
        "Ref_PlateTop",
    }
    for name, shape in refs:
        hf = common_volume(shape, front)
        hb = common_volume(shape, back)
        hd = common_volume(shape, door)
        flag = ""
        limit = 5.0
        if name == "Ref_OLED":
            limit = 16.0  # intentional snap lips
        if name.startswith("Ref_Screw"):
            limit = 10.0
        if name in watch and (hf > limit or hb > limit or hd > limit):
            flag = "  ** INTERFERENCE"
        if name.startswith("Ref_Screw") and (hf > limit or hb > limit or hd > limit):
            flag = "  ** SCREW HITS SOLID"
        lines.append("overlap %-16s front %6.1f  back %6.1f  door %6.1f%s" % (name, hf, hb, hd, flag))

    text = "\n".join(lines)
    print(text)
    if "**" in text:
        raise RuntimeError("interference in the assembly, see the overlap report")
    return text


def apply_colors(doc):
    for name, rgb in COLORS.items():
        obj = doc.getObject(name)
        if obj is None:
            continue
        view = getattr(obj, "ViewObject", None)
        if view is not None and hasattr(view, "ShapeColor"):
            view.ShapeColor = rgb


def main():
    L = layout(P)
    assert_fit(L)
    print("Building FrontBody...")
    front_shape = make_front_body(L)
    print("front valid", front_shape.isValid(), "vol", round(front_shape.Volume))

    print("Building BackCover...")
    back_shape = make_back_cover(L)
    print("back valid", back_shape.isValid(), "vol", round(back_shape.Volume))

    print("Building BatteryDoor...")
    door_shape = make_battery_door(L)
    print("door valid", door_shape.isValid(), "vol", round(door_shape.Volume))

    refs = make_references(L)

    for name, shape in (("FrontBody", front_shape), ("BackCover", back_shape), ("BatteryDoor", door_shape)):
        if not shape.isValid() or shape.Volume < 1000:
            raise RuntimeError("%s is invalid or empty" % name)

    report(L, front_shape, back_shape, door_shape, refs)

    doc = App.newDocument("lora_node_enclosure")
    printable = doc.addObject("App::DocumentObjectGroup", "Printable")
    reference = doc.addObject("App::DocumentObjectGroup", "Reference")
    write_spreadsheet(doc, L)
    for name, shape, group in (
        ("FrontBody", front_shape, printable),
        ("BackCover", back_shape, printable),
        ("BatteryDoor", door_shape, printable),
    ):
        add_feature(doc, name, shape, group)
    for name, shape in refs:
        add_feature(doc, name, shape, reference)
    doc.recompute()
    apply_colors(doc)
    os.makedirs(FREECAD_DIR, exist_ok=True)
    doc.saveAs(FCSTD)
    print("saved", FCSTD)
    export_all(doc)
    print("DONE")
    return doc


# freecadcmd executes this file twice in one process. Build once.
if not getattr(App, "_lora_node_built", False):
    App._lora_node_built = True
    main()
