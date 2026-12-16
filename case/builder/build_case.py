"""Mizunagi enclosure (top + bottom shell) built from the Gerber outline / KiCad PCB.

Frame: CAD X = x_kicad - 202.0, CAD Y = 63.075 - y_kicad  (board centre = origin, top view = KiCad top view)
       Z = 0 at PCB bottom face, PCB top face at Z = 1.6
"""
import math, sys, os
HERE = os.path.dirname(os.path.abspath(__file__))
import cadquery as cq

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "out")
os.makedirs(OUT, exist_ok=True)

# ---------------- parameters (mm) ----------------
CX, CY = 202.0, 63.075            # board centre in KiCad coords
T_PCB = 1.6
GAP = 0.30                        # PCB edge -> inner wall
WALL = 4.2                        # 1.5 of outer wall stays behind the 1.2 slot that frees the snap arms
Z_PART = -0.6                     # parting plane
FLOOR_TOP = -2.0                  # inner floor (2.0 under PCB for through-hole legs)
FLOOR_T = 2.4                     # 0.8 engraved text + 1.6 solid
CEIL_IN = 8.0                     # inner ceiling (jack top = 6.85)
CEIL_T = 2.0
LEDGE_IN = 1.2                    # bottom ledge supports PCB edge by this much
TONGUE_T, TONGUE_TOP = 1.5, 1.4
GROOVE_T, GROOVE_TOP = 1.7, 1.7      # tongue 1.5 + 0.2 (JLC3DP assembled-part clearance)
FIL = 1.2
BOSS_OD = 5.0
STANDOFF_OD = 6.0                  # bottom stand-off: wall around the 2.6 pin hole = 1.7
PIN_D, PIN_BOT = 1.8, -1.0           # locating pin on the top shell (PCB hole is 2.2)
PIN_HOLE_D, PIN_HOLE_BOT = 2.6, -1.4   # blind hole in the bottom stand-off
# snap-fit arms (bottom shell) / windows (top shell)
SNAP_W, ARM_TOP, HOOK_Z0, HOOK_Z1, HOOK_OUT = 8.0, 7.2, 4.1, 5.8, 2.45   # hook catches 0.45 behind the lip; lead-in 25 deg off vertical
ARM_ROOT = -2.6                      # arm is freed down into the floor: ~8 mm of flexing length up to the hook (was ~6)
HOOK_RISE = 1.732                    # underside 30 deg off vertical (was 45): pulls apart with a light tug   # distances from PCB edge: arm 0.3..1.2, hook tip 1.9
Z_TOP = CEIL_IN + CEIL_T
Z_BOT = FLOOR_TOP - FLOOR_T

def K(x, y):  # kicad -> cad
    return (x - CX, CY - y)

# ---------------- board outline (exact, from Gerber Edge.Cuts) ----------------
s22, c22 = math.sin(math.radians(22.5)), math.cos(math.radians(22.5))
s45 = math.sqrt(0.5)
R = 3.0
def arc(center, a, b, mid):  # kicad coords; returns (mid, end)
    cx, cy = center
    return (K(cx + R * mid[0], cy + R * mid[1]), K(*b))

def outline_wp():
    wp = cq.Workplane("XY").moveTo(*K(160.3, 41.65))
    segs = [
        ("arc", (163.3, 41.65), (-s45, -s45), (163.3, 38.65)),
        ("line", (226.507359, 38.65)),
        ("arc", (226.507359, 41.65), (s22, -c22), (228.62868, 39.52868)),
        ("line", (242.82132, 53.72132)),
        ("arc", (240.7, 55.842641), (c22, -s22), (243.7, 55.842641)),
        ("line", (243.7, 84.5)),
        ("arc", (240.7, 84.5), (s45, s45), (240.7, 87.5)),
        ("line", (180.942641, 87.5)),
        ("arc", (180.942641, 84.5), (-s22, c22), (178.82132, 86.62132)),
        ("line", (161.17868, 68.97868)),
        ("arc", (163.3, 66.857359), (-c22, s22), (160.3, 66.857359)),
    ]
    for sg in segs:
        if sg[0] == "line":
            wp = wp.lineTo(*K(*sg[1]))
        else:
            _, c, d, e = sg
            wp = wp.threePointArc(K(c[0] + R * d[0], c[1] + R * d[1]), K(*e))
    return wp.close()

def prism(off, z0, z1):
    """outline offset by `off` extruded z0..z1"""
    w = outline_wp()
    if abs(off) > 1e-9:
        w = w.offset2D(off, "intersection")
    return w.extrude(z1 - z0).translate((0, 0, z0))

# the two chamfered corners carry the USB-C (top right) and the 3.5 mm jack (bottom left). There the outer face is pulled in
# to CH_OFF from the PCB edge (wall 1.5) so the connectors sit <= 2 mm behind the surface and the openings can hug them.
CH_OFF = 1.8
CHAMFERS = {"usb": (50.175, +1, 1.8), "jack": (-46.725, -1, 1.8)}   # USB corner back to 1.5 wall: the plug now seats on the bezel, not the wall
#   # PCB chamfer line X + Y = c (CAD frame), outward sign, outer face offset
# USB-C corner: wall 1.2 (connector 1.5 behind the surface); jack corner: wall 1.5
def chamfer_half(name, dist, z0, z1, side="out"):
    """half space beyond (side='out') or inside a plane parallel to the PCB chamfer at `dist` from it"""
    c, sg, _ = CHAMFERS[name]
    big = 300.0
    y0 = 0.0 if side == "out" else -big
    b = cq.Workplane("XY").box(big, big, z1 - z0, centered=(True, False, False)).translate((0, y0, z0))
    ang = -45.0 if sg > 0 else 135.0
    n = (sg * math.sqrt(0.5), sg * math.sqrt(0.5))
    t = sg * c * math.sqrt(0.5) + dist
    return b.rotate((0, 0, 0), (0, 0, 1), ang).translate((n[0] * t, n[1] * t, 0))
def outer_prism(off, z0, z1, ch_off=None):
    p = prism(off, z0, z1)
    chs = {}
    for nm, (_c, _sg, base) in CHAMFERS.items():
        chs[nm] = base + (off - (GAP + WALL)) if ch_off is None else ch_off
        p = p.cut(chamfer_half(nm, chs[nm], z0 - 1, z1 + 1))
    try:
        p = p.edges("|Z").edges(cq.selectors.BoxSelector((-200, -200, z0 - 1), (200, 200, z1 + 1))).fillet(0.0001) if False else p
        sel = [e for e in p.edges("|Z").vals() if abs(e.Length() - (z1 - z0)) < 1e-3]
        new = []
        for e in sel:
            x, y = e.Center().x, e.Center().y
            for nm, (c, sg, _b) in CHAMFERS.items():
                if abs(sg * (x + y) * math.sqrt(0.5) - (sg * c * math.sqrt(0.5) + chs[nm])) < 1e-3:
                    new.append(e)
        if new:
            p = p.newObject(new).fillet(2.0)
    except Exception as ex:
        print("chamfer fillet failed", ex)
    return p
def ring(off_out, off_in, z0, z1):
    return prism(off_out, z0, z1).cut(prism(off_in, z0 - 1, z1 + 1))

# ---------------- connectors / features (kicad coords -> cad) ----------------
H5 = K(163.3, 41.65)
H4 = K(235.35, 84.6)

def edge_cutter(conn_xy_k, conn_dist_to_edge, normal_k, shape, z_center, start=0.0, length=5.0, **kw):
    """cutter normal to a flat wall, open down to the parting plane (Z_PART). conn_xy_k: connector origin (kicad).
    normal_k: outward unit normal (kicad)."""
    cx, cy = K(*conn_xy_k)
    n = (normal_k[0], -normal_k[1])          # y flip
    px, py = cx + n[0] * conn_dist_to_edge, cy + n[1] * conn_dist_to_edge
    t = (-n[1], n[0])
    def plane(zc):
        return cq.Plane(origin=(px + n[0] * start, py + n[1] * start, zc), xDir=(t[0], t[1], 0), normal=(n[0], n[1], 0))
    if shape == "circle":
        main = cq.Workplane(plane(z_center)).circle(kw["d"] / 2).extrude(length)
        w = kw["d"]
    else:
        main = cq.Workplane(plane(z_center)).sketch().rect(kw["w"], kw["h"]).vertices().fillet(kw["r"]).finalize().extrude(length)
        w = kw["w"]
    # straight-sided lower half so the opening is U-shaped and reaches Z_PART exactly
    zlo = Z_PART
    low = cq.Workplane(plane((zlo + z_center) / 2)).rect(w, z_center - zlo).extrude(length)
    return main.union(low)

# USB-C J1 : (233.2257, 51.187223) rot135, front at +local Y, 4.9934 mm from the chamfer edge
USB_W, USB_H, USB_ZC, USB_R = 13.0, 7.0, 3.2, 3.0
# 3.5 mm jack U13 : (170.957107, 69.701219) rot135, nose at 6.4036+1.196, axis 4.1 above PCB bottom
JACK_D, JACK_ZC = 9.0, T_PCB + 2.5
d_usb = (189.1 - (233.2257 - 51.187223)) / math.sqrt(2)
d_jack = (101.255888 - 92.2) / math.sqrt(2)

cutters = []
cutters.append(edge_cutter((233.2257, 51.187223), d_usb, (s45, -s45), "rr", USB_ZC, start=GAP, length=5.0, w=USB_W, h=USB_H, r=USB_R))
cutters.append(edge_cutter((170.957107, 69.701219), d_jack, (-s45, s45), "circle", JACK_ZC, start=GAP, length=5.0, d=JACK_D))

# side buttons (Alps SKRTLAE010) : actuator toward the nearest straight edge
# left (3 normal buttons): 4.0 x 3.6 rounded slot ; right (BOOT / RESET): small round hole for a paper clip
CAP_W, CAP_H = 4.6, 3.0                   # button face: wide along the wall, height set by the actuator / parting line
BTN_W, BTN_H, BTN_ZC = CAP_W + 0.4, CAP_H + 0.4, T_PCB + 1.7      # 0.2 per side (JLC3DP SLA assembled-part clearance)
PC_D, PC_H, PC_ZC = 2.0, 2.0, T_PCB + 1.7
btn_left = [47.275, 53.875, 61.475]     # y_kicad, edge x=160.3
btn_right = [75.5, 81.2]                # y_kicad, edge x=243.7 (SW2, SW1) - production Gerber Y9423: both moved 1.825 mm north
def btn_cut(x_edge, y_k, sgn, round_hole=False):
    X, Y = K(x_edge, y_k)
    if round_hole:
        pl = cq.Plane(origin=(X, Y, PC_ZC), xDir=(0, 1, 0), normal=(sgn, 0, 0))
        return cq.Workplane(pl).circle(PC_D / 2).extrude(6.0)                 # round 2.0 mm paperclip hole
    pl = cq.Plane(origin=(X, Y, BTN_ZC), xDir=(0, 1, 0), normal=(sgn, 0, 0))
    return cq.Workplane(pl).sketch().rect(BTN_W, BTN_H).vertices().fillet(0.9).finalize().extrude(5.0)
for y in btn_left:
    cutters.append(btn_cut(160.3, y, -1))
for y in btn_right:
    cutters.append(btn_cut(243.7, y, +1, True))

cutters = cutters[2:]                     # USB-C / jack openings are rebuilt below (connector chamfers)
cut_all = cutters[0]
for c in cutters[1:]:
    cut_all = cut_all.union(c)

# ---------------- snap-fit helpers (canonical frame: X = along wall, Y = outward distance from PCB edge, Z up) ----------------
SNAPS = [  # (kind, kicad coordinate along the wall)
    ("top", 190.0), ("top", 215.0), ("bottom", 195.0), ("bottom", 225.0), ("right", 66.0)]
def snap_frame(shape, kind, c):
    if kind == "top":      px, py = K(c, 38.65); n = (0, 1)
    elif kind == "bottom": px, py = K(c, 87.5);  n = (0, -1)
    elif kind == "left":   px, py = K(160.3, c); n = (-1, 0)
    else:                  px, py = K(243.7, c); n = (1, 0)
    ang = math.degrees(math.atan2(n[1], n[0])) - 90.0
    return shape.rotate((0, 0, 0), (0, 0, 1), ang).translate((px, py, 0))
def box_c(x0, x1, y0, y1, z0, z1):
    return cq.Workplane("XY").box(x1 - x0, y1 - y0, z1 - z0, centered=False).translate((x0, y0, z0))
def hook_c(w):
    da = GAP + TONGUE_T
    prof = [(da, HOOK_Z0), (HOOK_OUT, HOOK_Z0 + (HOOK_OUT - da) * HOOK_RISE), (HOOK_OUT, HOOK_Z1), (da, ARM_TOP)]   # steep underside -> easy hand release
    return cq.Workplane("YZ").polyline(prof).close().extrude(w).translate((-w / 2, 0, 0))
def arm_c():
    arm = box_c(-SNAP_W / 2, SNAP_W / 2, GAP, GAP + TONGUE_T, ARM_ROOT, ARM_TOP)
    return arm.union(hook_c(SNAP_W))
def slit_c():   # frees the arm on all sides down to ARM_ROOT: side slits, a 0.5 slot behind it, and the PCB ledge / floor in front
    w, g = SNAP_W / 2, 1.2                     # every slot around the arm >= 1.2 wide so uncured resin washes out
    return (box_c(w, w + g, -1.3, GAP + TONGUE_T + g, ARM_ROOT, TONGUE_TOP + 0.2)
            .union(box_c(-w - g, -w, -1.3, GAP + TONGUE_T + g, ARM_ROOT, TONGUE_TOP + 0.2))
            .union(box_c(-w - g, w + g, GAP + TONGUE_T, GAP + TONGUE_T + g, ARM_ROOT, Z_PART + 0.01))
            .union(box_c(-w - g, w + g, -1.3, GAP, FLOOR_TOP, 0.01))
            .union(box_c(-w - g, w + g, GAP - g, GAP, ARM_ROOT, FLOOR_TOP + 0.01)))
def pocket_c():  # clearance in the lid's inner half-wall for arm + its deflection
    return box_c(-SNAP_W / 2 - 0.7, SNAP_W / 2 + 0.7, 0.0, GAP + GROOVE_T, Z_PART - 0.1, ARM_TOP + 0.4)
def window_c():  # hidden catch pocket inside the lid's outer lip: 1.2 of skin stays outside, so the snaps cannot be seen
    z_catch = HOOK_Z0 + (GAP + GROOVE_T - GAP - TONGUE_T) * HOOK_RISE - 0.1      # pocket edge 0.1 below where the underside meets the lip
    return box_c(-SNAP_W / 2 - 0.3, SNAP_W / 2 + 0.3, GAP + GROOVE_T - 0.1, HOOK_OUT + 0.15, z_catch, ARM_TOP + 0.2)

# ---------------- bottom shell ----------------
bot = outer_prism(GAP + WALL, Z_BOT, Z_PART).faces("<Z").edges().fillet(FIL)
bot = bot.cut(prism(GAP, FLOOR_TOP, Z_PART + 1))                    # cavity
bot = bot.union(ring(GAP + TONGUE_T, GAP, Z_PART, TONGUE_TOP))      # tongue
bot = bot.union(ring(GAP, -LEDGE_IN, FLOOR_TOP, 0.0))               # PCB ledge
for (hx, hy) in (H5, H4):                                           # stand-offs with a blind pin hole
    st = cq.Workplane("XY").workplane(offset=FLOOR_TOP - 0.5).center(hx, hy).circle(STANDOFF_OD / 2).extrude(0.5 - FLOOR_TOP)
    bot = bot.union(st)
for (kind, c) in SNAPS:
    bot = bot.cut(snap_frame(slit_c(), kind, c))
    bot = bot.union(snap_frame(arm_c(), kind, c))
for (hx, hy) in (H5, H4):
    bot = bot.cut(cq.Workplane("XY").workplane(offset=PIN_HOLE_BOT).center(hx, hy).circle(PIN_HOLE_D / 2).extrude(0.5 - PIN_HOLE_BOT))
bot = bot.cut(cut_all)
# pry notch: a 10 x 0.8 mm slot in the bottom shell's top edge on the back wall (between the two snaps there).
# A coin or fingernail goes in and twists; from the side it reads as part of the parting line.
PRY_W, PRY_H, PRY_D = 10.0, 0.8, 1.2
_pp = cq.Plane(origin=(0, GAP + WALL + 0.01, Z_PART), xDir=(1, 0, 0), normal=(0, -1, 0))
_pry = cq.Workplane(_pp).slot2D(PRY_W, 2 * PRY_H, 0).extrude(PRY_D, taper=35)      # rounded ends + sloped sides: a soft scoop
bot = bot.cut(snap_frame(_pry, "bottom", 210.0))

# ---------------- top shell ----------------
top = outer_prism(GAP + WALL, Z_PART, Z_TOP).faces(">Z").edges().fillet(FIL)
top = top.cut(prism(GAP, Z_PART - 1, CEIL_IN))                      # cavity
top = top.cut(ring(GAP + GROOVE_T, GAP, Z_PART - 1, GROOVE_TOP))   # groove for the tongue
for (kind, c) in SNAPS:
    top = top.cut(snap_frame(pocket_c(), kind, c)).cut(snap_frame(window_c(), kind, c))
# recess on the inside of the left wall: holds the flange of the button caps (flange 5.2 x 2.8 vs slot 4.0 x 3.6 -> cannot fall out)
CAP_FL_W, CAP_FL_H, CAP_FL_T = 6.0, 3.2, 1.65      # dead travel to the actuator (d = 0.19) = 0.16; 0.6 between neighbouring flanges
POCKET_W, POCKET_H, POCKET_D = 6.4, 3.6, 2.0       # pocket floor at d = 1.1
_yc = btn_left[1]                                                   # one merged recess for all three flanges (no thin ribs between them)
_dx = [_yc - y for y in btn_left]
top = top.cut(snap_frame(box_c(min(_dx) - POCKET_W / 2, max(_dx) + POCKET_W / 2, 0.2, POCKET_D,
                               BTN_ZC - POCKET_H / 2, BTN_ZC + POCKET_H / 2), "left", _yc))
for (hx, hy) in (H5, H4):                                           # post that presses the PCB + locating pin
    boss = cq.Workplane("XY").workplane(offset=T_PCB).center(hx, hy).circle(BOSS_OD / 2).extrude(CEIL_IN - T_PCB + 0.5)
    pin = (cq.Workplane("XY").workplane(offset=PIN_BOT).center(hx, hy).circle(PIN_D / 2).extrude(T_PCB + 0.2 - PIN_BOT)
           .faces("<Z").chamfer(0.3))
    top = top.union(boss).union(pin)
# LED window: blind pocket from the inside, leaves a thin translucent skin (LED_SKIN) over the 10 RGB LEDs (x 177.84..215.6, y 41.0)
LED_SKIN, LED_W = 1.5, 4.0
led_x0, led_x1 = 177.835714 - 1.6, 215.6 + 1.6
lx, ly = K((led_x0 + led_x1) / 2, 41.0)
led = cq.Workplane("XY").workplane(offset=CEIL_IN - 0.5).center(lx, ly).sketch().rect(led_x1 - led_x0, LED_W).vertices().fillet(1.0).finalize().extrude(0.5 + CEIL_T - LED_SKIN)
top = top.cut(led)
# ---------------- separate light guide (8001 resin) held in a channel under the LED window ----------------
# Outside, the lid stays 9000HE with the 1.5 mm skin over the LEDs. Inside, a separate clear/translucent guide sits with its top
# against that skin and its bottom ~0.55 above the LED tops (ST2020, ~0.95 high); if the strip turns out too dim only the
# guide needs reprinting. Two rails hanging from the ceiling hold it (small 0.1 mm crush ribs); the north rail is cut back
# where the snap arms flex inward.
LP = led_x1 - led_x0                                    # window length
GUIDE_W, GUIDE_BAR_W = LED_W - 0.4, LED_W - 1.6           # upper block 3.6 (in the channel / window), lower light bar 2.4
GUIDE_TOP, GUIDE_MID, GUIDE_Z0 = Z_TOP - LED_SKIN - 0.05, 5.0, T_PCB + 0.65 + 0.55    # SK6805-EC20 is 2.0 x 2.0 x 0.65
RAIL_T, RAIL_Z0 = 1.5, GUIDE_MID
ch_in = GUIDE_W / 2 + 0.1                                  # channel half width (0.1 clearance)
rx0, rx1 = lx - (LP - 0.4) / 2, lx + (LP - 0.4) / 2
rails = box_c(rx0, rx1, ly - ch_in - RAIL_T, ly - ch_in, RAIL_Z0, CEIL_IN + 0.05)          # south rail, full length
snap_x = [K(190.0, 0)[0], K(215.0, 0)[0]]
segs, x = [], rx0
for sx in sorted(snap_x):
    if sx - 5.6 > x:
        segs.append((x, min(rx1, sx - 5.6)))
    x = max(x, sx + 5.6)
if x < rx1:
    segs.append((x, rx1))
for a, b in segs:                                                                           # north rail, between snaps
    if b - a > 3.0:
        rails = rails.union(box_c(a, b, ly + ch_in, ly + ch_in + RAIL_T, RAIL_Z0, CEIL_IN + 0.05))
rib_pts = [(ly - ch_in, -1, xx) for xx in (rx0 + 4, lx, rx1 - 4)] + [(ly + ch_in, 1, (a + b) / 2) for a, b in segs if b - a > 3.0]
for (yf, sg, xx) in rib_pts:                     # crush ribs: r 0.4 half-cylinders standing 0.2 proud of the channel face
    rails = rails.union(cq.Workplane("XY").workplane(offset=RAIL_Z0 + 0.6).center(xx, yf + sg * 0.2).circle(0.4).extrude(CEIL_IN - RAIL_Z0 - 0.6))
top = top.union(rails)
LED_XS = [177.835714 + i * (215.6 - 177.835714) / 9 for i in range(10)]
def make_guide():
    g = (cq.Workplane("XY").workplane(offset=GUIDE_MID).center(lx, ly).sketch().rect(LP - 0.4, GUIDE_W).vertices().fillet(0.8)
         .finalize().extrude(GUIDE_TOP - GUIDE_MID))
    g = g.union(cq.Workplane("XY").workplane(offset=GUIDE_Z0).center(lx, ly).sketch().rect(LP - 0.6, GUIDE_BAR_W).vertices().fillet(0.6)
                .finalize().extrude(GUIDE_MID - GUIDE_Z0 + 0.05))
    # 90 deg cone dimple in the entry face over every LED: straight-up light is turned sideways along the bar -> one even strip
    for _x in LED_XS:
        _px, _py = K(_x, 41.0)
        g = g.cut(cq.Workplane("XY").add(cq.Solid.makeCone(1.0, 0.0, 1.0, pnt=cq.Vector(_px, _py, GUIDE_Z0 - 0.1), dir=cq.Vector(0, 0, 1))))
    return g
guide = make_guide()
SIDE_Z0, SIDE_Z1 = GROOVE_TOP, 4.8
# (north wall side-glow pocket removed: the north wall keeps its full thickness)
top = top.cut(cut_all)

# ---------------- connector chamfers: plain 1.5 mm wall (no tongue / groove), tight openings ----------------
WALLZONE = outer_prism(GAP + WALL, Z_BOT - 1, Z_TOP + 1).cut(prism(GAP, Z_BOT - 2, Z_TOP + 2))
OUTSIDE_PCB = prism(20.0, Z_BOT - 2, Z_TOP + 2).cut(prism(GAP, Z_BOT - 3, Z_TOP + 3))
def zbox(z0, z1):
    return cq.Workplane("XY").box(300, 300, z1 - z0, centered=(True, True, False)).translate((0, 0, z0))
JACK_SPLIT = JACK_ZC                      # local parting height on the jack corner: the round opening is split in half
for nm, zp in (("usb", Z_PART), ("jack", JACK_SPLIT)):
    # zone ends square to the straight walls, exactly where the corner arcs start -> no knife-edge wedges
    if nm == "usb":
        zone = box_c(24.507359, 200, 7.232359, 200, Z_BOT - 2, Z_TOP + 2)
    else:
        zone = box_c(-200, -21.057359, -200, -3.782359, Z_BOT - 2, Z_TOP + 2)
    bot = bot.cut(zone.intersect(OUTSIDE_PCB).intersect(zbox(Z_PART, Z_TOP + 1)))          # tongue off
    if zp > Z_PART:
        bot = bot.union(zone.intersect(WALLZONE).intersect(zbox(Z_PART - 0.01, zp)))       # raised wall under the jack
        top = top.cut(zone.intersect(OUTSIDE_PCB).intersect(zbox(Z_PART - 1, zp)))
    top = top.union(zone.intersect(WALLZONE).intersect(zbox(zp, CEIL_IN)))                 # groove filled: solid wall
def port_cutter(conn_xy_k, d_edge, normal_k, zc, profile, bevel, CH_OFF):
    """opening normal to the chamfer, from inside the PCB edge to beyond the outer face, with a 45 deg bevel at the surface"""
    cx, cy = K(*conn_xy_k)
    n = (normal_k[0], -normal_k[1])
    px, py = cx + n[0] * d_edge, cy + n[1] * d_edge
    t = (-n[1], n[0])
    def pl(d):
        return cq.Plane(origin=(px + n[0] * d, py + n[1] * d, zc), xDir=(t[0], t[1], 0), normal=(n[0], n[1], 0))
    main = profile(cq.Workplane(pl(-0.5)), 0.0).extrude(CH_OFF + 3.0)
    bev = profile(cq.Workplane(pl(CH_OFF - bevel)), 0.0).extrude(bevel + 0.3, taper=-45)   # grows outward: 45 deg bevel
    return main.union(bev)
USB_OPEN_W, USB_OPEN_H, USB_ZC2 = 10.0, 4.0, T_PCB + 1.58     # receptacle shell 8.94 x 3.16 (DEALON USB-TYPE-C-019)
JACK_OPEN_D = 6.2                                              # jack nose dia. 5.5 (PJ-393-8A)
def usb_prof(wp, grow):
    return wp.slot2D(USB_OPEN_W + 2 * grow, USB_OPEN_H + 2 * grow, 0)
def jack_prof(wp, grow):
    return wp.circle(JACK_OPEN_D / 2 + grow)
# USB-C: USB Type-C spec wants an effective receptacle shell length of 6.20 +/- 0.20 mm, i.e. the face the plug overmold
# seats against may sit at most ~0.2 mm in front of the receptacle (its front is flush with the PCB edge). So the opening is
# overmold sized (12.35 x 6.5 max) and goes back to 0.15 mm in front of the receptacle. Behind it an arch-shaped bezel hugs
# the receptacle, so looking into the opening shows the connector and white resin, not the inside of the case.
USB_FX, USB_FY, USB_FR, USB_EDGE = 233.2257, 51.187223, 135, 4.9934
OM_W, OM_TOP, OM_SEAT = 12.8, 6.7, 0.05   # receptacle shell 6.28 deep (DEALON drawing) -> effective length ~6.33                # overmold opening width, top z, seat face (d from the PCB edge)
def usb_box(x0, x1, d0, d1, z0, z1):
    th = math.radians(USB_FR); s_, c_ = math.sin(th), math.cos(th)
    pts = []
    for (a, b) in ((x0, USB_EDGE + d0), (x1, USB_EDGE + d0), (x1, USB_EDGE + d1), (x0, USB_EDGE + d1)):
        pts.append(K(USB_FX + a * c_ + b * s_, USB_FY - a * s_ + b * c_))
    return cq.Workplane("XY").workplane(offset=z0).polyline(pts).close().extrude(z1 - z0)
_ucx, _ucy = K(USB_FX, USB_FY)
_un = (math.sqrt(0.5), math.sqrt(0.5))                 # outward normal of the USB chamfer (CAD)
def _upl(d):
    t = USB_EDGE + d
    return cq.Plane(origin=(_ucx + _un[0] * t, _ucy + _un[1] * t, 0), xDir=(-_un[1], _un[0], 0), normal=(_un[0], _un[1], 0))
def _om_prof(wp, grow):
    return (wp.center(0, (Z_PART + OM_TOP) / 2).sketch().rect(OM_W + 2 * grow, OM_TOP - Z_PART + 2 * grow)
            .vertices(">Y").fillet(1.5 + grow).finalize())
_ch = CHAMFERS["usb"][2]
port_usb = _om_prof(cq.Workplane(_upl(OM_SEAT)), 0.0).extrude(_ch - OM_SEAT + 2.0)
port_usb = port_usb.union(_om_prof(cq.Workplane(_upl(_ch - 0.3)), 0.0).extrude(0.6, taper=-45))     # 0.3 bevel at the surface
_bz = usb_box(-OM_W / 2 - 1.0, OM_W / 2 + 1.0, -1.45, 0.6, T_PCB + 0.1, CEIL_IN + 0.05)            # bezel block (merges into the wall)
# receptacle front is a 8.64 x 3.16 stadium (DEALON drawing): the bezel follows its rounded top with 0.2 clearance and is
# open below the axis so the lid can still be lowered over the connector
_rw, _rh, _rz = 8.64 + 0.4, 3.16 + 0.4, T_PCB + 1.58
_clr = cq.Workplane(_upl(-2.0)).center(0, _rz).slot2D(_rw, _rh, 0).extrude(3.0)
_clr = _clr.union(cq.Workplane(_upl(-2.0)).center(0, (_rz + Z_PART - 1) / 2).rect(_rw, _rz - (Z_PART - 1)).extrude(3.0))
_bz = _bz.cut(_clr)
top = top.union(_bz.intersect(chamfer_half("usb", -1.45, Z_BOT - 2, Z_TOP + 2)))     # bezel 1.5 deep
top = top.cut(port_usb)
bot = bot.cut(usb_box(-OM_W / 2, OM_W / 2, OM_SEAT, 2.0, Z_PART, 1.0))     # PCB ledge trimmed to the seat face in front of the PCB edge
port_usb = cq.Workplane("XY")
port_jack = port_cutter((170.957107, 69.701219), d_jack, (-s45, s45), JACK_ZC, jack_prof, 0.5, CHAMFERS["jack"][2])
top = top.cut(port_jack)
bot = bot.cut(port_jack)
for _y in btn_right:                       # paperclip holes: no tongue/groove for +-3 mm around them, the lid wall is solid down to the parting line
    _fill = snap_frame(box_c(-3.0, 3.0, GAP, GAP + GROOVE_T + 0.05, Z_PART, GROOVE_TOP + 0.05), "right", _y)
    top = top.union(_fill)
    bot = bot.cut(snap_frame(box_c(-3.0 - 0.2, 3.0 + 0.2, GAP - 0.01, GAP + TONGUE_T + 0.2, Z_PART + 0.0, TONGUE_TOP + 0.3), "right", _y))
top = top.cut(cut_all)                      # re-cut the paperclip holes (and buttons) through the filled wall

# ---------------- engraved label on the underside (reads correctly from below; lower-left corner seen from the back) ----------------
LABEL_FONT = os.path.join(HERE, "fonts", "LINESeedJP-800-subset.ttf")     # LINE Seed JP ExtraBold (subset: only the glyphs used here)
LABEL_D = 0.8
LABEL_ITEMS = [  # (text, size, anchor, u, v)  back-view coords: u = -X, v = Y ; anchor corner of the text's bounding box
    ("Mizunagi", 5.0, "tr", 38.4, 21.1),               # upper right seen from the back
    ("High Fidelity USB Audio", 3.8, "bl", -38.4, -21.1)]  # lower left seen from the back (tagline from the PCB silkscreen)
def _label_solids():
    lab = None
    for txt, size, anc, u, v in LABEL_ITEMS:
        t = cq.Workplane("XY").text(txt, size, LABEL_D + 0.1, fontPath=LABEL_FONT, halign="left", valign="bottom")
        bb = t.val().BoundingBox()
        dx = u - (bb.xmax if anc[1] == "r" else bb.xmin)
        dy = v - (bb.ymax if anc[0] == "t" else bb.ymin)
        t = t.translate((dx, dy, 0))
        lab = t if lab is None else lab.union(t)
    return lab.mirror("YZ").translate((0, 0, Z_BOT - 0.1))     # back view -> CAD (mirror), engraved upward from the bottom face
label = _label_solids()
bot = bot.cut(label)

# ---------------- relief on the lid: ripples spreading from the LED bar (smooth cosine profile, tapering to flat at the edge) ----------------
import numpy as np
import shapely
from shapely.geometry import Polygon, LineString
from shapely.ops import linemerge, polygonize
from OCP.TColgp import TColgp_Array2OfPnt
from OCP.gp import gp_Pnt, gp_Vec
from OCP.GeomAPI import GeomAPI_PointsToBSplineSurface
from OCP.GeomAbs import GeomAbs_C2
from OCP.BRepBuilderAPI import BRepBuilderAPI_MakeFace
from OCP.BRepPrimAPI import BRepPrimAPI_MakePrism
RELIEF_H, RIPPLE_L, RIPPLE_CLEAR = 1.0, 5.6, 3.2     # crest height, wavelength, flat zone around the LED bar
EDGE_FLAT, EDGE_TAPER, GRID = 2.4, 6.0, 0.8
def _outline_poly(off):
    wire = outer_prism(off, 0, 1).faces(">Z").val().outerWire()
    lines = [LineString([tuple(round(v, 4) for v in e.positionAt(i / 40.0).toTuple()[:2]) for i in range(41)]) for e in wire.Edges()]
    return max(polygonize(linemerge(lines)), key=lambda g: g.area)
lid_poly = _outline_poly(GAP + WALL)            # (uses outer_prism, see _outline_poly)
xs_ = np.arange(-46.0, 46.0 + GRID, GRID)
ys_ = np.arange(-29.0, 29.0 + GRID, GRID)
XX, YY = np.meshgrid(xs_, ys_, indexing="ij")
pts_ = shapely.points(XX.ravel(), YY.ravel())
inside_ = shapely.contains(lid_poly, pts_)
d_edge = np.where(inside_, shapely.distance(pts_, lid_poly.boundary), 0.0).reshape(XX.shape)
hw_, hh_ = (led_x1 - led_x0) / 2 - 1.0, LED_W / 2 - 1.0                # LED bar as a rounded rectangle (corner radius 1)
qx, qy = np.abs(XX - lx) - hw_, np.abs(YY - ly) - hh_
d_bar = np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - 1.0
def _smooth(t):
    t = np.clip(t, 0, 1)
    return t * t * (3 - 2 * t)
env = _smooth((d_edge - EDGE_FLAT) / EDGE_TAPER) * _smooth((d_bar - RIPPLE_CLEAR) / 2.0)
HZ = RELIEF_H * env * (1 - np.cos(2 * np.pi * (d_bar - RIPPLE_CLEAR) / RIPPLE_L)) / 2
SINK = 0.05                                                      # relief base sits 0.05 below the lid top so it fuses without coplanar faces
arr = TColgp_Array2OfPnt(1, XX.shape[0], 1, XX.shape[1])
for i in range(XX.shape[0]):
    for j in range(XX.shape[1]):
        arr.SetValue(i + 1, j + 1, gp_Pnt(float(XX[i, j]), float(YY[i, j]), float(Z_TOP - SINK + HZ[i, j])))
surf = GeomAPI_PointsToBSplineSurface(arr, 3, 8, GeomAbs_C2, 0.004).Surface()
face_ = BRepBuilderAPI_MakeFace(surf, 1e-6).Face()
relief = cq.Workplane("XY").add(cq.Shape.cast(BRepPrimAPI_MakePrism(face_, gp_Vec(0, 0, -1.2)).Shape()))
relief = relief.intersect(outer_prism(GAP + WALL - EDGE_FLAT, Z_TOP - 1.5, Z_TOP + RELIEF_H + 1))
top = top.union(relief)
print("relief height max", round(float(HZ.max()), 2))


# ---------------- reference PCB + connectors (for fit check only) ----------------
pcb = prism(0, 0, T_PCB)
for (hx, hy) in (H5, H4):
    pcb = pcb.cut(cq.Workplane("XY").workplane(offset=-1).center(hx, hy).circle(1.1).extrude(5))

jack_step = os.path.join(HERE, "models", "AUDIO-TH_PJ-393-8A.step")
js = cq.importers.importStep(jack_step).solids().vals()[18]       # main body only
# model -> board: rotate +45 deg about Z (see notes), shift 0.3 in model-x so jack pads sit on PCB pads
th = math.radians(135)
s_, c_ = math.sin(th), math.cos(th)
jx, jy = 170.957107, 69.701219
off_x = (jx - CX) + 0.3 * s_
off_y = (CY - jy) - 0.3 * c_
jack = cq.Workplane("XY").add(js).rotate((0, 0, 0), (0, 0, 1), 45).translate((off_x, off_y, T_PCB))

def box_local(fx, fy, frot, lx0, lx1, ly0, ly1, z0, z1):
    """box defined in footprint-local coords (kicad convention), returned in CAD frame"""
    th = math.radians(frot); s, c = math.sin(th), math.cos(th)
    pts = []
    for (a, b) in ((lx0, ly0), (lx1, ly0), (lx1, ly1), (lx0, ly1)):
        xk = fx + a * c + b * s
        yk = fy - a * s + b * c
        pts.append(K(xk, yk))
    return cq.Workplane("XY").workplane(offset=z0).polyline(pts).close().extrude(z1 - z0)

usb = cq.Workplane(_upl(-7.94)).center(0, T_PCB + 1.58).slot2D(8.64, 3.16, 0).extrude(7.927)   # DEALON USB-TYPE-C-019 shell: 8.64 x 3.16 stadium, 7.35 long incl. pins
sw = []
for (x, y, r) in [(162.15, 47.275, -90), (162.15, 53.875, -90), (162.15, 61.475, -90), (240.95, 75.5, 90), (240.95, 81.2, 90)]:
    sw.append(box_local(x, y, r, -2.25, 2.25, -1.35, 1.21, T_PCB, T_PCB + 3.3))
    sw.append(box_local(x, y, r, -1.0, 1.0, 1.21, 2.04, T_PCB + 0.7, T_PCB + 2.7))     # actuator dia. 2 at 1.7 above the PCB (SKRTLAE010 datasheet)

# back-stops: a rib hanging from the lid 0.2 behind each side switch. When a button is pressed hard the switch body (and
# the PCB, which can shift ~0.2 on its locating pins) is stopped by the lid instead of the solder joints taking the load.
# Left and right ribs together leave the PCB 0.4 of side play, so print tolerance cannot make them clamp it.
BACKSTOP_GAP, BACKSTOP_T = 0.2, 1.5
for (x, y, r) in [(162.15, 47.275, -90), (162.15, 53.875, -90), (162.15, 61.475, -90), (240.95, 75.5, 90), (240.95, 81.2, 90)]:
    zb = T_PCB + 0.2 if x < 200 else T_PCB + 1.4          # right side: stays above Q2 (SOT-23) and R23 behind the switches
    top = top.union(box_local(x, y, r, -2.0, 2.0, -1.35 - BACKSTOP_GAP - BACKSTOP_T, -1.35 - BACKSTOP_GAP, zb, CEIL_IN + 0.05))

# ---------------- button caps for the 3 normal (left) buttons - print 3x ----------------
SYM_H, SYM_STROKE = 0.8, 0.8      # JLC3DP SLA minimum emboss: 0.8 high x 0.8 wide
def symbol(kind, d_face):
    """raised marking on the outer face of the cap, canonical frame (Y outward); all edges rounded 0.3"""
    pl = cq.Plane(origin=(0, d_face - 0.05, BTN_ZC), xDir=(1, 0, 0), normal=(0, 1, 0))
    h = SYM_H + 0.05
    wp = cq.Workplane(pl)
    if kind == "plus":
        sy = wp.rect(2.2, SYM_STROKE).extrude(h).union(cq.Workplane(pl).rect(SYM_STROKE, 2.2).extrude(h))
        sy = sy.edges("|Y").fillet(0.3)
    elif kind == "minus":
        sy = wp.rect(2.2, SYM_STROKE).extrude(h).edges("|Y").fillet(0.3)
    else:
        sy = wp.circle(1.0).extrude(h)                                # mode: solid dot, 2.0 mm across
    return sy.faces(">Y").edges().fillet(0.3)

def make_cap(kind="plus"):
    """canonical wall frame: Y = outward distance d from the PCB edge, Z = height. flange d 0.5..1.1 sits in the lid pocket,
    plug d 1.1..(wall outer + 0.6) goes through the 4.0 x 3.6 slot and sticks out 0.6 mm. Dead travel to the actuator tip (d = 0.19) = 0.31 mm."""
    def pl(d): return cq.Plane(origin=(0, d, BTN_ZC), xDir=(1, 0, 0), normal=(0, 1, 0))
    d0 = POCKET_D - CAP_FL_T
    d_face = GAP + WALL                # plug face flush with the outer wall; the 0.8 mm symbol stands proud of it
    fl = cq.Workplane(pl(d0)).sketch().rect(CAP_FL_W, CAP_FL_H).vertices().fillet(0.6).finalize().extrude(CAP_FL_T)
    plug = cq.Workplane(pl(POCKET_D)).sketch().rect(CAP_W, CAP_H).vertices().fillet(0.7).finalize().extrude(d_face - POCKET_D)
    cap = fl.union(plug).faces(">Y").edges().fillet(0.3)
    return cap.union(symbol(kind, d_face))
CAP_KINDS = ["plus", "minus", "mode"]            # SW3 = VOL_UP, SW4 = VOL_DWN, SW5 = FUNC (MODE)
caps = [snap_frame(make_cap(k), "left", y) for k, y in zip(CAP_KINDS, btn_left)]

def vol(a):
    return sum(s.Volume() for s in a.solids().vals())

if __name__ == "__main__":
    cq.exporters.export(top, f"{OUT}/Mizunagi_Case_Top.step")
    cq.exporters.export(bot, f"{OUT}/Mizunagi_Case_Bottom.step")
    cq.exporters.export(top, f"{OUT}/Mizunagi_Case_Top.stl", tolerance=0.01, angularTolerance=0.1)
    cq.exporters.export(bot, f"{OUT}/Mizunagi_Case_Bottom.stl", tolerance=0.01, angularTolerance=0.1)
    ref = pcb.union(jack).union(usb)
    for s_b in sw:
        ref = ref.union(s_b)
    cq.exporters.export(ref, f"{OUT}/Mizunagi_PCB_Reference.step")
    asm = cq.Assembly(name="Mizunagi_Case")
    asm.add(bot, name="Case_Bottom", color=cq.Color(0.25, 0.25, 0.28, 1))
    asm.add(top, name="Case_Top", color=cq.Color(0.6, 0.62, 0.66, 1))
    asm.add(ref, name="PCB_Reference", color=cq.Color(0.0, 0.45, 0.25, 1))
    for i, c in enumerate(caps):
        asm.add(c, name=f"Button_Cap_{CAP_KINDS[i]}", color=cq.Color(0.9, 0.5, 0.1, 1))
    asm.add(guide, name="Light_Guide", color=cq.Color(0.8, 0.9, 1.0, 0.6))
    cq.exporters.export(guide, f"{OUT}/Mizunagi_Light_Guide.step")
    cq.exporters.export(guide, f"{OUT}/Mizunagi_Light_Guide.stl", tolerance=0.01, angularTolerance=0.1)
    gb = guide.val().BoundingBox()
    print("guide bbox", round(gb.xlen, 2), round(gb.ylen, 2), round(gb.zlen, 2), "vol", round(vol(guide), 1))
    print("guide vs top (crush ribs only)", round(vol(guide.intersect(top)), 4), "guide vs pcb ref", round(vol(guide.intersect(ref)), 4),
          "guide vs bottom", round(vol(guide.intersect(bot)), 4))
    for k in CAP_KINDS:
        cq.exporters.export(make_cap(k).rotate((0, 0, 0), (1, 0, 0), 90), f"{OUT}/Mizunagi_Button_Cap_{k.capitalize()}.step")
    # the three caps joined by 1.5 x 1.5 mm runners so the print file meets JLC3DP's minimum size (10 x 2 x 2 mm) - cut the runners after printing
    PITCH = CAP_FL_W + 3.0
    cs = None
    for i, k in enumerate(CAP_KINDS):
        c = make_cap(k).translate((i * PITCH, 0, 0))
        cs = c if cs is None else cs.union(c)
    d_lo, d_hi = POCKET_D - CAP_FL_T, POCKET_D
    for i in range(len(CAP_KINDS) - 1):
        x0 = i * PITCH + CAP_FL_W / 2 - 0.3
        runner = box_c(x0, x0 + PITCH - CAP_FL_W + 0.6, d_lo, d_hi, BTN_ZC - 0.75, BTN_ZC + 0.75)
        # V notches 0.3 mm outside each flange edge -> 0.8 x 0.8 mm neck, snaps off by hand (flange side stays inside the case)
        for xn in (x0 + 0.3 + 0.3, x0 + PITCH - CAP_FL_W + 0.6 - 0.3 - 0.3):
            top_v = cq.Workplane("XY").polyline([(xn - 0.7, d_hi + 0.01), (xn + 0.7, d_hi + 0.01), (xn, d_hi - 0.7)]).close().extrude(3.0).translate((0, 0, BTN_ZC - 1.5))
            # polyline is drawn in the XY plane (x, d) and extruded along Z, which is the canonical "height" axis
            runner = runner.cut(cq.Workplane("XY").add(top_v.val().moved(cq.Location(cq.Vector(0, 0, 0)))))
            for sg in (-1, 1):
                zf = BTN_ZC + sg * 0.75
                side_v = cq.Workplane("XZ").polyline([(xn - 0.35, zf + sg * 0.01), (xn + 0.35, zf + sg * 0.01), (xn, zf - sg * 0.35)]).close().extrude(-3.0).translate((0, d_lo - 0.75, 0))
                runner = runner.cut(side_v)
        cs = cs.union(runner)
    cs = cs.rotate((0, 0, 0), (1, 0, 0), 90)
    zmin = cs.val().BoundingBox().zmin
    cs = cs.translate((0, 0, -zmin))
    cq.exporters.export(cs, f"{OUT}/Mizunagi_Button_Caps_Set.step")
    bb = cs.val().BoundingBox()
    print("caps set bbox", round(bb.xlen, 2), round(bb.ylen, 2), round(bb.zlen, 2), "solids", len(cs.solids().vals()))
    asm.save(f"{OUT}/Mizunagi_Case_Assembly.step")
    print("top vol", round(vol(top), 1), "bottom vol", round(vol(bot), 1))
    for nm, shp in (("top", top), ("bottom", bot)):
        bb = shp.val().BoundingBox()
        print(nm, "bbox", [round(v, 2) for v in (bb.xmin, bb.xmax, bb.ymin, bb.ymax, bb.zmin, bb.zmax)], "solids", len(shp.solids().vals()), "valid", shp.val().isValid())
    # interference check vs reference parts
    for nm, shp in (("top", top), ("bottom", bot)):
        for pn, part in (("pcb", pcb), ("jack", jack), ("usb", usb)):
            print("interf", nm, pn, round(vol(shp.intersect(part)), 4))
        print("interf", nm, "switches", round(sum(vol(shp.intersect(b)) for b in sw), 4))
    print("top-bottom overlap", round(vol(top.intersect(bot)), 4))
    for i, c in enumerate(caps):
        print("cap", i + 1, "vs top", round(vol(top.intersect(c)), 4), "bot", round(vol(bot.intersect(c)), 4), "sw", round(sum(vol(c.intersect(b)) for b in sw), 4))
    print("jack bbox", [round(v, 2) for v in (lambda b: (b.xmin, b.xmax, b.ymin, b.ymax, b.zmin, b.zmax))(jack.val().BoundingBox())])
