"""NEXUS Touchpad v7.4.1 - v7.4 with the switch pocket resized for the 10 mm slide switch.
v7.4 - v7.2.2 made 21.3 mm tall, top flush with the Sofle rim; M2.5 x 12 screws.
v7.2.2 - v7.2.1 + nano centre rib (pin-row solder joints clear).
v7.2.1 - v7.2 + pocket in the bottom end wall for the display plug + wire bend.
v7.2 - taller case for a 7.4 mm KP-603048 LiPo (48.4 x 29.8 x 7.4).
v6 notes follow. Vertical module for the inner side of either Sofle half.
Magnets loaded from inside (round 4x2 mm pockets, 0.8 mm skin), slide-switch power, 6x6 tactile reset.
Tolerances tuned for PLA. XY = the display STEP's own coordinates (PCB corner = 0,0).
Z: 0 = bottom of the case, H = top of the cover glass (flush with the rim).
Set RESET=6x6x8 in the environment to build the finger-press reset variant.
"""
import os
import cadquery as cq

# ---------------- parameters (mm) ----------------
CLR = 0.25            # gap between cover glass and rim (PLA: holes print small)
WALL = 1.6            # rim wall outside the glass
FLOOR = 1.2
BATT_T = 7.4          # KP-603048 as measured by the seller (48.4 x 29.8 x 7.4)
BATT_W, BATT_L = 29.8, 48.4
BATT_GAP = 0.4        # battery top -> tallest display back component
NANO_W, NANO_L = 18.0, 33.3
MAG_D, MAG_DEPTH = 4.2, 2.1   # 4x2 mm disc magnets, glued flush
MAG_Z = 4.0
CHAMFER = 0.8

# display geometry from the STEP
GL_X0, GL_X1, GL_Y0, GL_Y1, GL_R = -1.81, 90.64, -2.93, 58.08, 6.0   # cover glass
GLASS_T = 1.1                                                        # cover glass thickness
PCB_X0, PCB_X1, PCB_Y0, PCB_Y1 = -0.01, 83.45, -0.01, 55.17
STACK = 6.3            # glass top -> PCB back
COMP = 2.3             # tallest common back-side component
STANDOFF = 4.0         # SMT standoffs below the PCB back
HOLES = [(4.80, 4.80), (78.64, 4.80), (4.80, 50.36), (78.64, 50.36)]

KB_RIM_H = 21.3      # v7.4: Sofle shell, desk to rim (z -6.6 .. 14.7): touchpad top flush with the keyboard rim
H = KB_RIM_H
BATT_GAP = round(H - FLOOR - BATT_T - COMP - STACK, 2)   # = 4.1 mm of breathing room above the battery
PCB_BACK = H - STACK
STANDOFF_END = PCB_BACK - STANDOFF
SCREW_L = 12.0                                   # M2.5 x 12 from below (CM 2.5x12 in your kit)
SCREW_HOLE = 3.1                                # M2.5 clearance; absorbs the 0.2-0.26 mm hole-position mismatch between drawing and STEP
CB_DEPTH = round(STANDOFF_END + 3.0 - SCREW_L, 2)  # head recess so ~3 mm of thread bites

def rbox(x0, y0, x1, y1, r, z0, h):
    """Rounded-corner box from z0 to z0+h."""
    w = (cq.Workplane("XY").workplane(offset=z0).center((x0 + x1) / 2, (y0 + y1) / 2)
         .rect(x1 - x0, y1 - y0).extrude(h))
    return w.edges("|Z").fillet(r) if r > 0 else w

# outer body
OX0, OX1 = GL_X0 - CLR - WALL, GL_X1 + CLR + WALL
OY0, OY1 = GL_Y0 - CLR - WALL, GL_Y1 + CLR + WALL
body = rbox(OX0, OY0, OX1, OY1, GL_R + CLR + WALL, 0, H)
body = body.faces(">Z or <Z").edges().chamfer(CHAMFER)

# glass pocket (top band, flush rim)
glass_pocket = rbox(GL_X0 - CLR, GL_Y0 - CLR, GL_X1 + CLR, GL_Y1 + CLR, GL_R + CLR, H - GLASS_T, GLASS_T + 1)
body = body.cut(glass_pocket)

# main cavity under the glass ledge: clears the PCB, opens to both short ends
CX0, CX1 = GL_X0 + 1.0, GL_X1 - 1.0
CY0, CY1 = PCB_Y0 - 0.3, PCB_Y1 + 0.3
cavity = rbox(CX0, CY0, CX1, CY1, 1.0, FLOOR, H - GLASS_T - FLOOR + 0.01)
body = body.cut(cavity)
# screw bosses up to the display's SMT standoffs (M2.5 x 6 from below)
for (x, y) in HOLES:
    boss = cq.Workplane("XY").workplane(offset=FLOOR).center(x, y).circle(3.0).extrude(STANDOFF_END - 0.1 - FLOOR)
    body = body.union(boss)
    hole = cq.Workplane("XY").workplane(offset=-1).center(x, y).circle(SCREW_HOLE / 2).extrude(H)
    cbore = cq.Workplane("XY").workplane(offset=-1).center(x, y).circle(2.6).extrude(1 + CB_DEPTH)
    body = body.cut(hole).cut(cbore)

# battery lying flat, long side along Y, centred on the old 34 x 50 bay; low locating ribs
BX0, BY0 = 14.0 + (34.0 - BATT_W) / 2, 2.6 + (50.0 - BATT_L) / 2
rib = (rbox(BX0 - 1.7, BY0 - 1.2, BX0 + BATT_W + 1.7, BY0 + BATT_L + 1.2, 1.0, FLOOR - 0.01, 1.51)
       .cut(rbox(BX0 - 0.5, BY0, BX0 + BATT_W + 0.5, BY0 + BATT_L, 0.8, FLOOR - 0.5, 3)))
# open the y-max rib for the wire lane and the y-min rib for the battery leads
rib = rib.cut(cq.Workplane("XY").box(BATT_W - 6, 6, 4).translate((BX0 + BATT_W / 2, BY0 + BATT_L + 1, FLOOR + 1)))
body = body.union(rib)

# nice!nano: along X, USB-C at the top (x-max) end, on 1 mm rails
NX1 = GL_X1 - 1.35
NX0 = NX1 - NANO_L
NYC = (PCB_Y0 + PCB_Y1) / 2
# v7.2.2: one centre rib instead of two edge rails, so the solder joints of the 2 pin rows never sit on plastic
rail = cq.Workplane("XY").workplane(offset=FLOOR).center((NX0 + NX1) / 2, NYC).rect(NANO_L - 6, 6.0).extrude(1.0)
body = body.union(rail)
stop = cq.Workplane("XY").workplane(offset=FLOOR).center(NX0 - 1.0, NYC).rect(1.2, NANO_W - 4).extrude(2.6)
body = body.union(stop)
for dy in (-NANO_W / 2 - 1.0, NANO_W / 2 + 0.2):
    body = body.union(cq.Workplane("XY").box(NANO_L - 8, 0.8, 2.6)
                      .translate(((NX0 + NX1) / 2, NYC + dy + 0.4, FLOOR + 1.3)))
USB_Z = FLOOR + 1.0 + 1.0 + 1.6
usb = (cq.Workplane("YZ").workplane(offset=OX1 - 4).center(NYC, USB_Z).rect(12.0, 6.6).extrude(6)
       .edges("|X").fillet(2.0))
body = body.cut(usb)

# 6x6 tactile buttons mounted sideways, plunger out through the top (x-max) wall
TAC = 6.0
def tactile(y, z, total_h, tip_x, hole_d):
    """body 6x6x3.5 behind the wall, plunger tip at tip_x; legs straddle a centre back-post"""
    global body
    back = tip_x - total_h
    body = body.cut(cq.Workplane("YZ").workplane(offset=CX1 - 0.5).center(y, z).circle(hole_d / 2).extrude(OX1 - CX1 + 2))
    body = body.union(cq.Workplane("XY").box(2.0, 2.4, z + 1.2 - FLOOR).translate((back - 1.0, y, FLOOR + (z + 1.2 - FLOOR) / 2)))
    for dy in (-TAC / 2 - 0.5, TAC / 2 + 0.5):                      # side guides
        body = body.union(cq.Workplane("XY").box(3.0, 0.8, z - FLOOR).translate((back + 1.6, y + dy, FLOOR + (z - FLOOR) / 2)))
# power: SS12D00-type mini slide switch (body 8.6 x 3.6 x 3.5, 4 mm lever), lying on its side,
# lever out through a slot in the top wall, tip 0.4 mm below the outside face
SW_Y, SW_Z = 9.0, FLOOR + 2.0
SW_L, SW_W, SW_H, SW_LEVER = 10.0, 4.0, 4.5, 4.0   # v7.4.1: your switch: body up to 10 mm long, lever 4 mm long x 2.8 mm wide
sw_front = OX1 - 0.4 - SW_LEVER
sw_back = sw_front - SW_H
body = body.cut(cq.Workplane("XY").box(OX1 - CX1 + 2, 5.6, 3.0).translate(((CX1 + OX1) / 2, SW_Y, SW_Z)))   # lever slot: 2.8 lever + ~1.5 travel + clearance
for dy in (-SW_L / 2 - 0.65, SW_L / 2 + 0.65):            # end blocks take the sliding force (10.3 mm gap)
    body = body.union(cq.Workplane("XY").box(SW_H, 1.0, SW_W).translate(((sw_front + sw_back) / 2, SW_Y + dy, FLOOR + SW_W / 2)))
for dy in (-SW_L / 2 + 0.5, SW_L / 2 - 0.5):              # back posts, pins pass between them
    body = body.union(cq.Workplane("XY").box(1.0, 1.0, SW_W).translate((sw_back - 0.5, SW_Y + dy, FLOOR + SW_W / 2)))
# reset: 6x6 tactile
RS_Y, RS_Z = 44.5, FLOOR + 3.0
if os.environ.get("RESET", "6x6x6") == "6x6x8":
    tactile(RS_Y, RS_Z, 8.0, OX1 - 0.6, 3.8)       # 4.5 mm plunger, tip 0.6 mm below the face: fingernail press
else:
    tactile(RS_Y, RS_Z, 6.0, CX1 - 0.05, 2.4)      # 2.5 mm plunger behind a 2.4 mm pin hole

# hidden 6x2 mm N52 magnets, loaded from INSIDE: pockets open to the cavity only, 0.8 mm skin outside
# (x position, height) pairs matched to the Sofle inner wall; the two at the top sit higher
MAGS = [(11.0, 4.8), (21.5, 4.8), (32.0, 4.8), (42.5, 4.8), (53.0, 4.8), (63.0, 9.1), (73.0, 9.1)]
MAG_X = [m[0] for m in MAGS]
SKIN, MAG_T, MAG_DIA, SLOT_CLR = 0.8, 2.0, 6.0, 0.2    # 6x2 mm N52 discs, 6.4 mm round pockets
for x, z in MAGS:
    for yf, cf, sgn in ((OY0, CY0, 1), (OY1, CY1, -1)):
        start = yf + sgn * SKIN                      # round pocket: from the 0.8 mm skin, open to the cavity
        length = abs((cf + sgn * 0.5) - start)
        body = body.cut(cq.Workplane("XY").add(cq.Solid.makeCylinder(
            MAG_DIA / 2 + SLOT_CLR, length, cq.Vector(x, start, z), cq.Vector(0, sgn, 0))))

# shallow relief opposite the keyboard's power/reset window, both long sides
REL_X, REL_Z, REL_DEPTH = (17.9, 45.9), (8.5, H - 1.5), 1.2
for yf, sgn in ((OY0, 1), (OY1, -1)):
    y0, y1 = sorted((yf - sgn * 1.0, yf + sgn * REL_DEPTH))
    body = body.cut(cq.Workplane("XY").box(REL_X[1] - REL_X[0], y1 - y0, REL_Z[1] - REL_Z[0])
                    .translate(((REL_X[0] + REL_X[1]) / 2, (y0 + y1) / 2, (REL_Z[0] + REL_Z[1]) / 2)))

# microSD (TF) slot on the display back: STEP x 49.45..63.91, y 0.52..14.34, card exits toward the PCB edge.
# In the case (display flipped) it sits against the y-max long wall. A latched card can stick out ~2 mm past
# the socket, so cut a hidden recess into the INSIDE of that wall (no hole outside, magnets untouched).
SD_X0, SD_X1 = 49.45 - 0.5, 63.91 + 0.5
SD_Z0, SD_Z1 = PCB_BACK - 2.1 - 0.5, PCB_BACK + 0.2
SD_DEPTH = 1.5
body = body.cut(cq.Workplane("XY").box(SD_X1 - SD_X0, SD_DEPTH + 0.5, SD_Z1 - SD_Z0)
                .translate(((SD_X0 + SD_X1) / 2, CY1 + (SD_DEPTH - 0.5) / 2, (SD_Z0 + SD_Z1) / 2)))

# Interface 2 plug: the mated 15-pin plug and its wire bend stick out past the display PCB edge (x = 0) at the
# bottom (x-min) end. Pocket the INSIDE of that end wall: 2.0 mm deeper (to x = CX0 - 2.0), over the connector's
# width, from the floor up to just under the glass ledge. Leaves ~0.85 mm of outer wall; nothing shows outside.
PLUG_POCKET = 2.0
PP_Y0, PP_Y1 = 55.15 - 38.44 - 1.5, 55.15 - 16.74 + 1.5          # connector span in case Y, +1.5 mm each side
PP_Z0, PP_Z1 = FLOOR, H - GLASS_T - 1.2                            # keep a 1.2 mm ledge under the glass
body = body.cut(cq.Workplane("XY").box(PLUG_POCKET + 0.5, PP_Y1 - PP_Y0, PP_Z1 - PP_Z0)
                .translate((CX0 - PLUG_POCKET / 2 + 0.25, (PP_Y0 + PP_Y1) / 2, (PP_Z0 + PP_Z1) / 2)))

case = body
if __name__ == "__main__":
    import sys
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    suf = "" if os.environ.get("RESET", "6x6x6") != "6x6x8" else "_reset6x6x8"
    cq.exporters.export(case, f"{out}/nexus_touchpad_case_v7_4_1{suf}.step")
    cq.exporters.export(case, f"{out}/nexus_touchpad_case_v7_4_1{suf}.stl", tolerance=0.02, angularTolerance=0.1)
    bb = case.val().BoundingBox()
    print("H", H, "PCB_BACK", PCB_BACK, "STANDOFF_END", STANDOFF_END)
    print("size", round(bb.xlen, 2), round(bb.ylen, 2), round(bb.zlen, 2))
    print("outer", OX0, OX1, OY0, OY1, "magnets x", MAG_X)
    print("valid", case.val().isValid(), "volume", round(case.val().Volume(), 1))
