"""
t_hmi_box.py - 3D printable box for the LilyGO T-HMI energy display

Two parts: a back shell that holds the board, and a front bezel with a
window for the display. Made with FreeCAD (1.0) from the command line:

  cd enclosure
  freecadcmd -c "exec(open('t_hmi_box.py').read())"

Writes t_hmi_back.stl, t_hmi_bezel.stl and t_hmi_box.step (both parts and a
simple model of the board, for checking) to the current folder, and checks
that the board model does not collide with the box.

Coordinates: the board seen from the front (display side), in landscape
with the USB-C connector on the left. x along the 79.5 mm side, y along the
50.4 mm side, from the lower left corner of the board. z = 0 is the back
side of the board, z is positive towards the display.

The board outline, holes, connectors and buttons are taken from LilyGO's
T-HMI.dxf and the pinout picture (https://github.com/Xinyuan-LilyGO/T-HMI).
The heights (HEIGHTS below) are not in the drawing: measure your board and
change them if they differ.

This file is part of the VSCP (https://www.vscp.org)
The MIT License (MIT)
Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
"""

import math
import os

import FreeCAD as App
import Mesh
import MeshPart
import Part

V = App.Vector

# ---------------------------------------------------------------------------
# The board (from T-HMI.dxf)

PCB_W = 79.5  # x
PCB_H = 50.4  # y
PCB_CHAMFER = 4.0  # 45 degree corners
HOLES = [(2.5, 5.0), (77.0, 5.0), (2.5, 45.4), (77.0, 45.4)]  # M2, 2.0 mm

# Display module on the front, and the window over its touch/active area
DISP = (6.6, 0.2, 75.3, 50.2)  # x0, y0, x1, y1
WINDOW_CX, WINDOW_CY = 43.0, 25.3
WINDOW_W, WINDOW_H = 61.0, 46.0  # 2.8" active area is 57.6 x 43.2

# Left edge (x = 0): connectors on the back side, centre y
USB_Y = 25.3
DC5V_Y = 13.5
BAT_Y = 37.0
# Top edge (y = PCB_H): parts on the back side, centre x
SD_X = 19.5
SWITCH_X = 31.3  # ON/OFF slide switch
RST_X = 38.5
BOOT_X = 45.2
# Bottom edge (y = 0): Grove connectors, centre x
GROVE_X = [60.0, 46.6, 33.2]
# Reed switch (IO21) on the back side near the bottom edge
REED_X = 15.7

# ---------------------------------------------------------------------------
# HEIGHTS: measure these on your board

PCB_T = 1.6  # Board thickness
DISP_H = 4.5  # Display module (with touch panel) above the board
BACK_H = 7.0  # Free space behind the board (tallest part: the Grove connectors, ~6 mm)
USB_Z = -1.6  # Centre of the USB-C connector (on the back side)
PH_Z = -2.6  # Centre of the 5 V and battery connectors (PH2.0)
SIDE_Z = -1.5  # Centre of the SD card slot and the side buttons
GROVE_Z = -3.2  # Centre of the Grove connector openings

# ---------------------------------------------------------------------------
# The box

CLEAR = 0.4  # Board to inner wall
WALL = 2.4
FLOOR = 2.0
RADIUS = 3.0  # Outer corners
BEZEL_T = 1.8
BEZEL_GAP = 0.4  # Bezel to display glass (the bezel must not press on the touch panel)
SCREW_PILOT = 1.7  # M2 self-tapping screws into plastic
SCREW_CLEAR = 2.4
SCREW_HEAD = 4.2  # Countersink in the bezel

GROVE_OPENINGS = True  # Openings for the three Grove connectors
PH_OPENINGS = True  # Openings for the 5 V and battery cables
KEYHOLES = True  # Keyholes in the back for hanging on a wall

Z_BOTTOM = -BACK_H - FLOOR
Z_BEZEL = PCB_T + DISP_H + BEZEL_GAP  # Underside of the bezel = top of the walls
X0, Y0 = -CLEAR - WALL, -CLEAR - WALL  # Outer corner
OUT_W = PCB_W + 2 * (CLEAR + WALL)
OUT_H = PCB_H + 2 * (CLEAR + WALL)


def box(x0, y0, z0, x1, y1, z1):
    return Part.makeBox(x1 - x0, y1 - y0, z1 - z0, V(x0, y0, z0))


def cyl(x, y, z, r, h, d=V(0, 0, 1)):
    return Part.makeCylinder(r, h, V(x, y, z), d)


def rounded_plate(z0, h):
    b = Part.makeBox(OUT_W, OUT_H, h, V(X0, Y0, z0))
    edges = [e for e in b.Edges if abs(e.Vertexes[0].Point.z - e.Vertexes[1].Point.z) > 1e-6]
    return b.makeFillet(RADIUS, edges)


def chamfered_rect(x0, y0, x1, y1, c, z0, h):
    pts = [V(x0 + c, y0, z0), V(x1 - c, y0, z0), V(x1, y0 + c, z0), V(x1, y1 - c, z0),
           V(x1 - c, y1, z0), V(x0 + c, y1, z0), V(x0, y1 - c, z0), V(x0, y0 + c, z0)]
    return Part.Face(Part.makePolygon(pts + [pts[0]])).extrude(V(0, 0, h))


def slot_x(xc, z, w, h, y0, y1):
    """Opening through a wall along y, w wide (x), h high (z), round ends top/bottom."""
    r = min(w, h) / 2
    if w >= h:
        s = box(xc - w / 2 + r, y0, z - r, xc + w / 2 - r, y1, z + r)
        s = s.fuse(cyl(xc - w / 2 + r, y0, z, r, y1 - y0, V(0, 1, 0)))
        return s.fuse(cyl(xc + w / 2 - r, y0, z, r, y1 - y0, V(0, 1, 0)))
    s = box(xc - r, y0, z - h / 2 + r, xc + r, y1, z + h / 2 - r)
    s = s.fuse(cyl(xc, y0, z - h / 2 + r, r, y1 - y0, V(0, 1, 0)))
    return s.fuse(cyl(xc, y0, z + h / 2 - r, r, y1 - y0, V(0, 1, 0)))


def slot_y(yc, z, w, h, x0, x1):
    """Opening through a wall along x, w wide (y), h high (z), rounded ends."""
    r = min(w, h) / 2
    s = box(x0, yc - w / 2 + r, z - r, x1, yc + w / 2 - r, z + r)
    s = s.fuse(cyl(x0, yc - w / 2 + r, z, r, x1 - x0, V(1, 0, 0)))
    s = s.fuse(cyl(x0, yc + w / 2 - r, z, r, x1 - x0, V(1, 0, 0)))
    if h > w:
        s = s.fuse(box(x0, yc - w / 2, z - h / 2 + r, x1, yc + w / 2, z + h / 2 - r))
    return s


def back_shell():
    shell = rounded_plate(Z_BOTTOM, Z_BEZEL - Z_BOTTOM)
    # Cavity: the board outline plus the clearance, chamfered corners leave
    # solid corners for the bezel screws
    c = PCB_CHAMFER - CLEAR * math.sqrt(2) + 2 * CLEAR
    cavity = chamfered_rect(-CLEAR, -CLEAR, PCB_W + CLEAR, PCB_H + CLEAR, c, -BACK_H, BACK_H + Z_BEZEL + 1)
    shell = shell.cut(cavity)

    # Standoffs for the board, M2 screws from the front through the board
    for x, y in HOLES:
        shell = shell.fuse(cyl(x, y, -BACK_H, 2.25, BACK_H))
        shell = shell.cut(cyl(x, y, -BACK_H + 0.8, SCREW_PILOT / 2, BACK_H))

    # Bezel screws in the corners
    for x in (0, PCB_W):
        for y in (0, PCB_H):
            shell = shell.cut(cyl(x, y, Z_BEZEL - 10, SCREW_PILOT / 2, 11))

    left = (X0 - 1, CLEAR / 2)
    top = (PCB_H + CLEAR / 2, PCB_H + CLEAR + WALL + 1)
    bottom = (Y0 - 1, -CLEAR / 2)

    # Left wall: USB-C (the plug's metal part goes through), 5 V and battery
    shell = shell.cut(slot_y(USB_Y, USB_Z, 12.0, 6.5, *left))
    if PH_OPENINGS:
        for y in (DC5V_Y, BAT_Y):
            shell = shell.cut(slot_y(y, PH_Z, 8.0, 5.5, *left))

    # Top wall: SD card with a scoop for a finger nail, ON/OFF, RST pin hole
    shell = shell.cut(slot_x(SD_X, SIDE_Z, 15.0, 3.2, *top))
    scoop = cyl(SD_X, PCB_H + CLEAR + WALL + 3.6, SIDE_Z, 4.5, 15, V(0, 0, 1))
    scoop.translate(V(0, 0, -7.5))
    shell = shell.cut(scoop)
    shell = shell.cut(slot_x(SWITCH_X, SIDE_Z, 6.0, 4.0, *top))
    shell = shell.cut(cyl(RST_X, top[0], SIDE_Z, 1.2, top[1] - top[0], V(0, 1, 0)))

    # Top wall: BOOT, a tongue that bends in and presses the button
    yi, yo = PCB_H + CLEAR, PCB_H + CLEAR + WALL
    tw, tz0, tz1, gap = 7.0, -BACK_H + 1.0, SIDE_Z + 4.5, 0.8
    shell = shell.cut(box(BOOT_X - tw / 2 - gap, yi - 0.1, tz0, BOOT_X - tw / 2, yo + 0.1, tz1 + gap))
    shell = shell.cut(box(BOOT_X + tw / 2, yi - 0.1, tz0, BOOT_X + tw / 2 + gap, yo + 0.1, tz1 + gap))
    shell = shell.cut(box(BOOT_X - tw / 2 - gap, yi - 0.1, tz1, BOOT_X + tw / 2 + gap, yo + 0.1, tz1 + gap))
    shell = shell.cut(box(BOOT_X - tw / 2, yi - 0.1, tz0, BOOT_X + tw / 2, yi + 1.0, tz1))  # Thinner tongue
    shell = shell.fuse(box(BOOT_X - 1.5, yi + 0.4, SIDE_Z - 1.5, BOOT_X + 1.5, yi + 1.0, SIDE_Z + 1.5))  # Nub
    shell = shell.cut(cyl(BOOT_X, yo - 0.5, SIDE_Z, 1.8, 0.6, V(0, 1, 0)))  # Finger dimple

    # Bottom wall: Grove connectors, and a mark where a magnet works the reed switch
    if GROVE_OPENINGS:
        for x in GROVE_X:
            shell = shell.cut(slot_x(x, GROVE_Z, 10.5, 6.2, *bottom))
    shell = shell.cut(cyl(REED_X, Y0 - 0.1, SIDE_Z, 3.0, 0.7, V(0, 1, 0)))

    # Back: vents and keyholes
    for i in range(6):
        x = 27.0 + i * 5.0
        shell = shell.cut(box(x - 0.9, 14.0, Z_BOTTOM - 1, x + 0.9, 36.0, -BACK_H + 0.1))
    if KEYHOLES:
        for x in (20.0, 59.5):
            y = 38.0
            shell = shell.cut(cyl(x, y, Z_BOTTOM - 1, 3.6, FLOOR + 1.1))
            shell = shell.cut(box(x - 1.8, y, Z_BOTTOM - 1, x + 1.8, y + 5.0, -BACK_H + 0.1))
            shell = shell.cut(cyl(x, y + 5.0, Z_BOTTOM - 1, 1.8, FLOOR + 1.1))
    return shell.removeSplitter()


def bezel():
    b = rounded_plate(Z_BEZEL, BEZEL_T)
    # Window with a 45 degree edge on the outside, so the edges of the touch area can be reached
    ch = 1.2
    x0, x1 = WINDOW_CX - WINDOW_W / 2, WINDOW_CX + WINDOW_W / 2
    y0, y1 = WINDOW_CY - WINDOW_H / 2, WINDOW_CY + WINDOW_H / 2
    w = box(x0, y0, Z_BEZEL - 1, x1, y1, Z_BEZEL + BEZEL_T + 1)
    top_face = Part.makePolygon([V(x0 - ch, y0 - ch, Z_BEZEL + BEZEL_T + 0.01), V(x1 + ch, y0 - ch, Z_BEZEL + BEZEL_T + 0.01),
                                 V(x1 + ch, y1 + ch, Z_BEZEL + BEZEL_T + 0.01), V(x0 - ch, y1 + ch, Z_BEZEL + BEZEL_T + 0.01),
                                 V(x0 - ch, y0 - ch, Z_BEZEL + BEZEL_T + 0.01)])
    bot_face = Part.makePolygon([V(x0, y0, Z_BEZEL + BEZEL_T - ch), V(x1, y0, Z_BEZEL + BEZEL_T - ch),
                                 V(x1, y1, Z_BEZEL + BEZEL_T - ch), V(x0, y1, Z_BEZEL + BEZEL_T - ch),
                                 V(x0, y0, Z_BEZEL + BEZEL_T - ch)])
    w = w.fuse(Part.makeLoft([bot_face, top_face], True))
    b = b.cut(w)
    for x in (0, PCB_W):
        for y in (0, PCB_H):
            b = b.cut(cyl(x, y, Z_BEZEL - 1, SCREW_CLEAR / 2, BEZEL_T + 2))
            cs = Part.makeCone(SCREW_CLEAR / 2, SCREW_HEAD / 2, (SCREW_HEAD - SCREW_CLEAR) / 2,
                               V(x, y, Z_BEZEL + BEZEL_T - (SCREW_HEAD - SCREW_CLEAR) / 2 + 0.01))
            b = b.cut(cs)
    return b.removeSplitter()


def board_model():
    """The board with its parts as simple blocks, for the collision check."""
    parts = [chamfered_rect(0, 0, PCB_W, PCB_H, PCB_CHAMFER, 0, PCB_T)]
    parts.append(box(DISP[0], DISP[1], PCB_T, DISP[2], DISP[3], PCB_T + DISP_H))
    parts.append(box(0, USB_Y - 4.5, -3.2, 7.4, USB_Y + 4.5, 0))  # USB-C
    for y in (DC5V_Y, BAT_Y):
        parts.append(box(0, y - 3.0, -4.6, 6.0, y + 3.0, 0))  # PH2.0
    parts.append(box(SD_X - 7.0, PCB_H - 14.5, -1.9, SD_X + 7.0, PCB_H, 0))  # SD socket
    for x in (SWITCH_X, RST_X, BOOT_X):
        parts.append(box(x - 1.8, PCB_H - 3.5, -3.0, x + 1.8, PCB_H + 0.3, 0))  # Side switches
    for x in GROVE_X:
        parts.append(box(x - 5.0, 0, -5.8, x + 5.0, 8.0, 0))  # Grove
    for x, y in HOLES:  # M2 screw heads
        parts.append(cyl(x, y, PCB_T, 1.9, 1.3))
    return parts


def export(shape, name):
    mesh = MeshPart.meshFromShape(Shape=shape, LinearDeflection=0.03, AngularDeflection=0.2)
    mesh.write(name)
    print(f"{name}: {mesh.CountFacets} facets, {shape.Volume / 1000:.1f} cm3")


back = back_shell()
front = bezel()
board = board_model()

print(f"Box {OUT_W:.1f} x {OUT_H:.1f} x {Z_BEZEL + BEZEL_T - Z_BOTTOM:.1f} mm")
problems = 0
for i, part in enumerate(board):
    for name, shape in (("back", back), ("bezel", front)):
        v = part.common(shape).Volume
        if v > 0.01:
            problems += 1
            print(f"COLLISION: board part {i} and {name}: {v:.2f} mm3")
print("No collisions" if not problems else f"{problems} collisions")
for name, shape in (("back", back), ("bezel", front)):
    print(f"{name}: valid {shape.isValid()}, solids {len(shape.Solids)}")

export(back, "t_hmi_back.stl")
# The bezel is printed face down
front_print = front.copy()
front_print.rotate(V(0, 0, 0), V(1, 0, 0), 180)
export(front_print, "t_hmi_bezel.stl")
Part.makeCompound([back, front] + board).exportStep("t_hmi_box.step")
print("t_hmi_box.step: back, bezel and the board model")
