# Builds the Roth RS interface case in Autodesk Fusion: a base that screws to the wall, with the
# board screwed onto two standoffs, and a snap-on lid that covers the DevKit's antenna. Run inside
# Fusion (Scripts and Add-Ins, or the Fusion MCP); it rebuilds the "Case base" and "Case lid"
# components in the active design, so change a number and re-run.
#
# Coordinates match KiCad's STEP export of hardware/ (mm, z = 0 at the PCB's bottom face):
# board x 100..150, y -102..-50; the cable edge (USB-C, RJ12) is y -102, the antenna end y -50.
# For a visual check, open the board's STEP in its own document. From the repo root:
#   kicad-cli pcb export step --subst-models --no-dnp --no-unspecified -f \
#     -o hardware/case/board.step "hardware/Roth RS Interface.kicad_pcb"
# Mounting: screw the base to the wall (two pan-head screws, 3.5x15 into wood or 4x30 with plugs,
# cables pointing down), then
# press the heat-set inserts into the standoffs, screw the board on (2 x M3x5 through H1/H2), then
# snap the lid on.
# The "Dummy PCB" component is a printable stand-in for the board (same outline, holes at the pad
# positions, drawn oversize for FDM): plug the DevKit and the RJ12 into it to test cables in the case.
import adsk.core
import adsk.fusion

# Board (KiCad layout; heights measured on the parts)
X0, X1, Y0, Y1 = 100.0, 150.0, -102.0, -50.0
PCB_T = 1.6
DK_TOP = 18.0  # board top to the top of the DevKit in its female headers (measured)
ANT = 6.35  # DevKit antenna overhang past the board's top edge (y -50)
TAIL = 2.0  # THT leads below the PCB
HOLES = [(146.5, -53.5), (113.7, -96.5)]  # H1, H2 (M3, 3.2 mm)
USB_X = 121.23  # the DevKit's USB port, at the cable edge: 120.93 in Espressif's STEP model, ~121.4 on the test print; the UART port (106.47) stays covered
USB_ZC = PCB_T + 15.0  # port centre above the board: ~15.2 on the test print, 14.65 in the STEP model on 8.5 mm headers
USB_W, USB_H, USB_GAP = 8.94, 3.31, 0.2  # the port's metal shell, and the gap around it
PLUG_W, PLUG_H = 13.2, 7.2  # pocket for the cable's overmould (at most 12.35 x 6.5 by the USB-C spec), with room for tolerances
# The slot sits in a thin web at the bottom of the pocket, so the overmould gets close enough to the
# port for the plug to seat. The web reaches slightly into the cavity; the port's face is at y -101.8.
WEB_IN, WEB_T = 0.2, 0.6
JACK_X, JACK_W, JACK_H = 138.2, 12.2, 14.6  # RJ12 body: centre, width, height above the board
JACK_GAP = 0.3  # around the jack, also under it: its front 2.2 mm overhangs the board and ends flush with the case
REST = [(101.5, -100.5), (148.5, -100.5), (113.7, -51.2), (130.0, -51.2)]  # where the underside has no leads
WALL_SCREWS = [(113.7, -62.0), (113.7, -86.0)]  # under the DevKit, between its header rows
HEADER_ROWS_X, HEADER_Y1, PITCH = (102.27, 125.13), -51.575, 2.54  # DevKit socket, pin 1 at the antenna end
J1_X, J1_Y = 135.025, -93.45  # RJ12 footprint origin (far pin row)
J1_PINS = [(5.725 - 1.02 * i, 2.5 * (i % 2)) for i in range(6)]  # (x, y down) from the origin, as in KiCad
J1_PEGS = [(-2.685, 4.79), (9.035, 4.79)]

# Print (FDM, 0.4 mm nozzle)
WALL, FLOOR, ROOF = 2.0, 2.0, 1.6
CLR = 0.5  # board to inner wall (sides)
FRONT_CLR = 0.2  # board edge to the cable wall; with WALL it must add up to the RJ12's 2.2 mm overhang
HEADROOM = 2.5  # above the DevKit
STANDOFF_EXTRA = 1.5  # below the tails; leaves room for the wall screws' pan heads (~2.8 mm)
# CNC Kitchen M3 short heat-set insert: 3.0 long, 4.6 OD, 4.0 mm hole, 1.6 mm minimum wall
INSERT_HOLE, INSERT_DEPTH = 4.0, 4.0  # insert length + 1, so the displaced plastic has room
POST_D = 7.5  # INSERT_HOLE + 2 x 1.6, rounded up
REST_D = 2.5
SCREW_D = 4.5  # wall screws: clears 3.5 and 4 mm pan heads (heads up to ~3 mm tall fit under the board)
LIP_T, LIP_H, FIT = 0.8, 3.0, 0.05  # base lip the lid slides over (the smart relay's FIT 0.1 was a little loose)
LIP_INSET = 3.0  # lips stop short of the rounded corners, where the skirt would get thin
# Snap ridge on each long lip. It catches by SNAP - FIT. Gentle top flank to slide on, steep bottom
# flank to hold.
SNAP, SNAP_LEN = 0.5, 30.0
SNAP_UP, SNAP_DOWN = 1.0, 0.6  # flank heights above/below the ridge's peak (0.4 was very hard to pull off)
PRY_W, PRY_H = 10.0, 1.5  # slot in the base's edge at each snap: a screwdriver levers the lid off there
KEY = 6.0  # the right lip stops this much shorter at the antenna end, so the lid only fits one way round

# Looks
CORNER_R = 4.0  # vertical outside corners
TOP_R, BOTTOM_R = 1.5, 1.0  # lid top edge; base bottom edge (on the bed, so keep it small)
SEAM = 0.4  # chamfer on both halves at the parting line, and around the RJ12 cutout
SLOT_R, POCKET_R = 1.5, 2.5  # USB slot and plug pocket corners

# Dummy PCB holes, oversize because printed holes shrink
DUMMY_HEADER, DUMMY_JACK_PIN, DUMMY_PEG = 1.3, 1.2, 2.6
# Pegs in place of the M3 holes: they drop into the standoffs' empty insert holes. Print it top down.
DUMMY_POST_D, DUMMY_POST_L, DUMMY_POST_CHAMFER = 3.6, 3.0, 0.5

# Derived
STANDOFF = TAIL + STANDOFF_EXTRA
IX0, IX1 = X0 - CLR, X1 + CLR
IY0, IY1 = Y0 - FRONT_CLR, Y1 + ANT + 0.65  # cavity: the antenna fits inside
OX0, OX1, OY0, OY1 = IX0 - WALL, IX1 + WALL, IY0 - WALL, IY1 + WALL  # outside
Z_FLOOR_IN = -STANDOFF
Z_BOT = Z_FLOOR_IN - FLOOR
Z_SPLIT = PCB_T - JACK_GAP  # just below the board's top, so the overhanging RJ12 clears the base's wall
Z_ROOF_IN = PCB_T + DK_TOP + HEADROOM
Z_TOP = Z_ROOF_IN + ROOF
CX, CY = (X0 + X1) / 2, (IY0 + IY1) / 2

NEW = adsk.fusion.FeatureOperations.NewBodyFeatureOperation
JOIN = adsk.fusion.FeatureOperations.JoinFeatureOperation
CUT = adsk.fusion.FeatureOperations.CutFeatureOperation

def cm(v):
    return v / 10.0


def val(mm):
    return adsk.core.ValueInput.createByReal(cm(mm))


def _extrude(comp, prof, body, op, start, length, negative=False):
    ext = comp.features.extrudeFeatures
    inp = ext.createInput(prof, op)
    inp.startExtent = adsk.fusion.OffsetStartDefinition.create(val(start))
    direction = adsk.fusion.ExtentDirections
    inp.setOneSideExtent(
        adsk.fusion.DistanceExtentDefinition.create(val(length)),
        direction.NegativeExtentDirection if negative else direction.PositiveExtentDirection,
    )
    if body is not None:
        inp.participantBodies = [body]
    feature = ext.add(inp)
    return feature.bodies.item(0) if op == NEW else body


def _rect(sk, p0, p1, r):
    """Rectangle between two sketch points, with corner radius r (0 for square)."""
    lines = sk.sketchCurves.sketchLines.addTwoPointRectangle(p0, p1)
    if r > 0:
        arcs = sk.sketchCurves.sketchArcs
        n = lines.count
        for i in range(n):
            a, b = lines.item(i), lines.item((i + 1) % n)
            shared = next(p for p in (a.startSketchPoint, a.endSketchPoint)
                          if p in (b.startSketchPoint, b.endSketchPoint)
                          or any(p.geometry.isEqualTo(q.geometry)
                                 for q in (b.startSketchPoint, b.endSketchPoint)))
            arcs.addFillet(a, shared.geometry, b, shared.geometry, cm(r))
    sk.isVisible = False
    return sk.profiles.item(0)


def box(comp, body, op, x0, y0, x1, y1, z0, z1, r=0.0):
    sk = comp.sketches.add(comp.xYConstructionPlane)
    prof = _rect(sk, adsk.core.Point3D.create(cm(x0), cm(y0), 0),
                 adsk.core.Point3D.create(cm(x1), cm(y1), 0), r)
    return _extrude(comp, prof, body, op, z0, z1 - z0)


def cylinder(comp, body, op, x, y, d, z0, z1):
    sk = comp.sketches.add(comp.xYConstructionPlane)
    sk.sketchCurves.sketchCircles.addByCenterRadius(adsk.core.Point3D.create(cm(x), cm(y), 0), cm(d / 2))
    sk.isVisible = False
    return _extrude(comp, sk.profiles.item(0), body, op, z0, z1 - z0)


def edges_at_z(body, z):
    edges = adsk.core.ObjectCollection.create()
    for edge in body.edges:
        bb = edge.boundingBox
        if abs(bb.minPoint.z - cm(z)) < 1e-4 and abs(bb.maxPoint.z - cm(z)) < 1e-4:
            edges.add(edge)
    return edges


def fillet(comp, edges, r):
    fillets = comp.features.filletFeatures
    inp = fillets.createInput()
    inp.edgeSetInputs.addConstantRadiusEdgeSet(edges, val(r), True)
    fillets.add(inp)


def chamfer(comp, edges, d):
    chamfers = comp.features.chamferFeatures
    inp = chamfers.createInput2()
    inp.chamferEdgeSets.addEqualDistanceChamferEdgeSet(edges, val(d), False)
    chamfers.add(inp)


def _xz_sketch(comp):
    sk = comp.sketches.add(comp.xZConstructionPlane)
    normal = sk.xDirection.crossProduct(sk.yDirection)
    return sk, (1 if normal.y > 0 else -1)


def _xz(sk, x, z):
    return sk.modelToSketchSpace(adsk.core.Point3D.create(cm(x), 0, cm(z)))


def prism_y(comp, body, op, xz_points, y0, y1):
    """Polygon in the XZ plane (model x, z), extruded along +y from y0 to y1."""
    sk, s = _xz_sketch(comp)
    pts = [_xz(sk, x, z) for x, z in xz_points]
    lines = sk.sketchCurves.sketchLines
    for a, b in zip(pts, pts[1:] + pts[:1]):
        lines.addByTwoPoints(a, b)
    sk.isVisible = False
    return _extrude(comp, sk.profiles.item(0), body, op, s * y0, y1 - y0, negative=s < 0)


def rect_y(comp, body, op, x0, z0, x1, z1, r, y0, y1):
    """Rounded rectangle in the XZ plane, extruded along +y from y0 to y1."""
    sk, s = _xz_sketch(comp)
    prof = _rect(sk, _xz(sk, x0, z0), _xz(sk, x1, z1), r)
    return _extrude(comp, prof, body, op, s * y0, y1 - y0, negative=s < 0)


def snap_profile(face_x, outward, height, margin):
    zc = Z_SPLIT + LIP_H / 2
    return [(face_x, zc - SNAP_DOWN - margin), (face_x + outward * height, zc),
            (face_x, zc + SNAP_UP + margin)]


def build_base(comp):
    body = box(comp, None, NEW, OX0, OY0, OX1, OY1, Z_BOT, Z_SPLIT, r=CORNER_R)
    body.name = "Base"
    fillet(comp, edges_at_z(body, Z_BOT), BOTTOM_R)
    chamfer(comp, edges_at_z(body, Z_SPLIT), SEAM)
    # Lip on the long (left and right) walls only: the cable end has the openings.
    ly0, ly1 = IY0 + LIP_INSET, IY1 - LIP_INSET
    box(comp, body, JOIN, IX0 - LIP_T, ly0, IX0 + 0.01, ly1, Z_SPLIT - 0.01, Z_SPLIT + LIP_H)
    box(comp, body, JOIN, IX1 - 0.01, ly0, IX1 + LIP_T, ly1 - KEY, Z_SPLIT - 0.01, Z_SPLIT + LIP_H)
    box(comp, body, CUT, IX0, IY0, IX1, IY1, Z_FLOOR_IN, Z_SPLIT + LIP_H + 1)
    for x, y in HOLES:
        cylinder(comp, body, JOIN, x, y, POST_D, Z_FLOOR_IN - 0.01, 0)
        cylinder(comp, body, CUT, x, y, INSERT_HOLE, -INSERT_DEPTH, 0.1)
    for x, y in REST:
        cylinder(comp, body, JOIN, x, y, REST_D, Z_FLOOR_IN - 0.01, 0)
    for x, y in WALL_SCREWS:
        cylinder(comp, body, CUT, x, y, SCREW_D, Z_BOT - 0.1, Z_FLOOR_IN + 0.1)
    for face, out in ((IX0 - LIP_T, -1), (IX1 + LIP_T, 1)):
        prism_y(comp, body, JOIN, snap_profile(face + out * -0.01, out, SNAP + 0.01, 0.0),
                CY - SNAP_LEN / 2, CY + SNAP_LEN / 2)
    # Pry slots under the lid's edge, beside each snap; the lip's inner 0.8 mm stays.
    box(comp, body, CUT, OX0 - 1, CY - PRY_W / 2, IX0 - LIP_T, CY + PRY_W / 2, Z_SPLIT - PRY_H, Z_SPLIT + 1)
    box(comp, body, CUT, IX1 + LIP_T, CY - PRY_W / 2, OX1 + 1, CY + PRY_W / 2, Z_SPLIT - PRY_H, Z_SPLIT + 1)
    return body


def build_lid(comp):
    body = box(comp, None, NEW, OX0, OY0, OX1, OY1, Z_SPLIT, Z_TOP, r=CORNER_R)
    body.name = "Lid"
    fillet(comp, edges_at_z(body, Z_TOP), TOP_R)
    chamfer(comp, edges_at_z(body, Z_SPLIT), SEAM)
    box(comp, body, CUT, IX0, IY0, IX1, IY1, Z_SPLIT - 1, Z_ROOF_IN)
    # Recess for the base lip, and a groove for its snap ridge.
    ry0, ry1 = IY0 + LIP_INSET - FIT, IY1 - LIP_INSET + FIT
    rz = Z_SPLIT + LIP_H + FIT
    box(comp, body, CUT, IX0 - LIP_T - FIT, ry0, IX0 + 0.01, ry1, Z_SPLIT - 1, rz)
    box(comp, body, CUT, IX1 - 0.01, ry0, IX1 + LIP_T + FIT, ry1 - KEY, Z_SPLIT - 1, rz)
    for face, out in ((IX0 - LIP_T - FIT, -1), (IX1 + LIP_T + FIT, 1)):
        prism_y(comp, body, CUT, snap_profile(face - out * 0.01, out, SNAP + 0.1 - FIT, 0.1),
                CY - SNAP_LEN / 2 - 1, CY + SNAP_LEN / 2 + 1)
    # Cable end: a notch for the RJ12 up from the lid's edge, and for the USB port a slot in a
    # plug pocket, like the smart relay's.
    box(comp, body, CUT, JACK_X - JACK_W / 2 - JACK_GAP, OY0 - 1, JACK_X + JACK_W / 2 + JACK_GAP, IY0 + 1,
        Z_SPLIT - 1, PCB_T + JACK_H + JACK_GAP)
    rim = adsk.core.ObjectCollection.create()
    for edge in body.edges:
        bb = edge.boundingBox
        if (abs(bb.minPoint.y - cm(OY0)) < 1e-4 and abs(bb.maxPoint.y - cm(OY0)) < 1e-4
                and bb.minPoint.x > cm(JACK_X - JACK_W / 2 - JACK_GAP) - 1e-4
                and bb.maxPoint.x < cm(JACK_X + JACK_W / 2 + JACK_GAP) + 1e-4):
            rim.add(edge)
    chamfer(comp, rim, SEAM)  # the cutout's two sides and top
    pw, ph = PLUG_W / 2, PLUG_H / 2
    sw, sh = USB_W / 2 + USB_GAP, USB_H / 2 + USB_GAP
    web_y = IY0 + WEB_IN - WEB_T
    rect_y(comp, body, JOIN, USB_X - pw - 1, USB_ZC - ph - 1, USB_X + pw + 1, USB_ZC + ph + 1, POCKET_R,
           IY0 - 0.01, IY0 + WEB_IN)
    rect_y(comp, body, CUT, USB_X - pw, USB_ZC - ph, USB_X + pw, USB_ZC + ph, POCKET_R, OY0 - 1, web_y)
    rect_y(comp, body, CUT, USB_X - sw, USB_ZC - sh, USB_X + sw, USB_ZC + sh, SLOT_R, OY0 - 1, IY0 + 1)
    return body


def build_dummy(comp):
    body = box(comp, None, NEW, X0, Y0, X1, Y1, 0, PCB_T)
    body.name = "Dummy PCB"
    holes = [(x, HEADER_Y1 - PITCH * i, DUMMY_HEADER) for x in HEADER_ROWS_X for i in range(16)]
    holes += [(J1_X + dx, J1_Y - dy, DUMMY_JACK_PIN) for dx, dy in J1_PINS]
    holes += [(J1_X + dx, J1_Y - dy, DUMMY_PEG) for dx, dy in J1_PEGS]
    for x, y, d in holes:
        cylinder(comp, body, CUT, x, y, d, -0.1, PCB_T + 0.1)
    for x, y in HOLES:
        cylinder(comp, body, JOIN, x, y, DUMMY_POST_D, -DUMMY_POST_L, 0.01)
    chamfer(comp, edges_at_z(body, -DUMMY_POST_L), DUMMY_POST_CHAMFER)
    return body


def run(_context: str):
    app = adsk.core.Application.get()
    design = adsk.fusion.Design.cast(app.activeProduct)
    if design.designIntent == adsk.fusion.DesignIntentTypes.PartDesignIntentType:
        design.designIntent = adsk.fusion.DesignIntentTypes.HybridDesignIntentType  # two components
    root = design.rootComponent
    for occ in list(root.occurrences):
        if occ.component.name in ("Case base", "Case lid", "Dummy PCB"):
            occ.deleteMe()
    results = {}
    for name, build in (("Case base", build_base), ("Case lid", build_lid), ("Dummy PCB", build_dummy)):
        occ = root.occurrences.addNewComponent(adsk.core.Matrix3D.create())
        occ.component.name = name
        body = build(occ.component)
        bb = body.boundingBox
        results[name] = [round(v * 10, 2) for v in (bb.minPoint.x, bb.minPoint.y, bb.minPoint.z,
                                                     bb.maxPoint.x, bb.maxPoint.y, bb.maxPoint.z)]
    print(results)
    print(f"outside {OX1 - OX0:.1f} x {OY1 - OY0:.1f} x {Z_TOP - Z_BOT:.1f} mm, split at z {Z_SPLIT:.2f}")
